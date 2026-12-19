#include "lumen/engine/show_engine.hpp"
#include "lumen/clone/clone.hpp"
#include "lumen/home/home.hpp"
#include "lumen/attrdata/attrdata.hpp"
#include "lumen/paldata/paldata.hpp"
#include "lumen/progdata/progdata.hpp"
#include "lumen/progtools/progtools.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <utility>

namespace lumen::engine {
namespace {

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += c;
        }
    }
    return out;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
audio::Rgb hsvToRgb(double h, double s, double v) {
    h = h - std::floor(h);
    const double c = v * s, x = c * (1.0 - std::abs(std::fmod(h * 6.0, 2.0) - 1.0)), m = v - c;
    double r = 0, g = 0, b = 0;
    const int sector = static_cast<int>(h * 6.0) % 6;
    switch (sector) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return {r + m, g + m, b + m};
}
const char* waveformName(core::Waveform w) {
    switch (w) {
        case core::Waveform::Sine: return "SINE";
        case core::Waveform::Triangle: return "TRIANGLE";
        case core::Waveform::Saw: return "SAW";
        case core::Waveform::Square: return "SQUARE";
        case core::Waveform::Pulse: return "PULSE";
        case core::Waveform::Noise: return "NOISE";
    }
    return "SINE";
}
// Explicit ordered fixture list for an effect intent, encoded in the
// text param "fixtures" as comma-separated ids ("11,13,14"). Returns
// false on a malformed token; duplicates collapse, order is kept
// (phase spreads over this order). Empty text = not explicit.
bool parseFixtureIds(const std::string& text, std::vector<int>& out) {
    out.clear();
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos : comma - pos);
        if (tok.empty()) return false;
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 10);
        if (!end || *end != '\0' || v <= 0 || v > 100000) return false;
        if (std::find(out.begin(), out.end(), static_cast<int>(v)) == out.end())
            out.push_back(static_cast<int>(v));
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) return false;  // trailing comma
    }
    return !out.empty();
}
core::Waveform waveformFromName(const std::string& name, bool& ok) {
    const std::string n = upper(name);
    ok = true;
    if (n == "SINE") return core::Waveform::Sine;
    if (n == "TRIANGLE") return core::Waveform::Triangle;
    if (n == "SAW") return core::Waveform::Saw;
    if (n == "SQUARE") return core::Waveform::Square;
    if (n == "PULSE") return core::Waveform::Pulse;
    if (n == "NOISE") return core::Waveform::Noise;
    ok = false;
    return core::Waveform::Sine;
}
audio::Section sectionFromIndex(int i) {
    switch (i) {
        case 0: return audio::Section::Intro;
        case 1: return audio::Section::Build;
        case 2: return audio::Section::Drop;
        case 3: return audio::Section::Breakdown;
        case 4: return audio::Section::Outro;
        default: return audio::Section::Unknown;
    }
}

// Sneak scope/curve semantics mirror the sneak core
// (lumen::sneak::Engine::inScope/curveAt) so panel preview settings
// mean the same thing in the engine transition.
bool sneakInScope(const std::string& scope, const std::string& attribute) {
    if (scope == "all") return true;
    if (scope == "dimmer")
        return attribute == "DIMMER" || attribute == "SHUTTER" ||
               attribute == "STROBE";
    if (scope == "position")
        return attribute == "PAN" || attribute == "TILT";
    if (scope == "color")
        return attribute == "RED" || attribute == "GREEN" ||
               attribute == "BLUE" || attribute == "WHITE" ||
               attribute == "AMBER" || attribute == "UV" ||
               attribute == "CYAN" || attribute == "MAGENTA" ||
               attribute == "YELLOW" || attribute == "COLOR_WHEEL";
    if (scope == "beam")
        return attribute == "ZOOM" || attribute == "FOCUS" ||
               attribute == "IRIS" || attribute == "FROST" ||
               attribute == "PRISM" || attribute == "GOBO" ||
               attribute == "GOBO_ROT" || attribute == "ANIMATION";
    return false;
}
bool sneakValidScope(const std::string& scope) {
    return scope == "all" || scope == "dimmer" || scope == "position" ||
           scope == "color" || scope == "beam";
}
bool sneakValidCurve(const std::string& curve) {
    return curve == "linear" || curve == "smooth" ||
           curve == "ease-in" || curve == "ease-out";
}
double sneakCurveAt(const std::string& curve, double t) {
    const double x = std::clamp(t, 0.0, 1.0);
    if (curve == "smooth") return x * x * (3.0 - 2.0 * x);
    if (curve == "ease-in") return x * x;
    if (curve == "ease-out") return 1.0 - (1.0 - x) * (1.0 - x);
    return x;  // linear
}

// Progdata canonicalization/validation + hex framing (defined with
// the progdata session below; used by SHOWEXEC persistence above it).
bool progdataCanonicalize(progdata::Profile& profile);
std::string progdataHexEncode(const std::string& value);
bool progdataHexDecode(const std::string& text, std::string& out);
// Attrdata canonicalization/snapshot codec (defined with the
// attrdata session below; used by SHOWEXEC persistence above it).
bool attrdataCanonicalize(AttrdataProfile& profile);
std::string attrdataSnapshotEncode(const AttrdataProfile& profile);
bool attrdataSnapshotDecode(const std::string& text,
                            AttrdataProfile& out);
// Paldata canonicalization/snapshot codec (defined with the
// paldata session below; used by SHOWEXEC persistence above it).
bool paldataCanonicalize(PaldataProfile& profile);
std::string paldataSnapshotEncode(const PaldataProfile& profile);
bool paldataSnapshotDecode(const std::string& text,
                           PaldataProfile& out);

} // namespace

// ---------------------------------------------------------------- FrameView
std::uint8_t FrameView::channel(int universe, int channel1to512) const {
    if (channel1to512 < 1 || channel1to512 > core::kChannelsPerUniverse) return 0;
    for (const auto& u : universes)
        if (u.universe == universe)
            return u.effective[static_cast<std::size_t>(channel1to512 - 1)];
    return 0;
}
std::uint8_t FrameView::requestedChannel(int universe, int channel1to512) const {
    if (channel1to512 < 1 || channel1to512 > core::kChannelsPerUniverse) return 0;
    for (const auto& u : universes)
        if (u.universe == universe)
            return u.requested[static_cast<std::size_t>(channel1to512 - 1)];
    return 0;
}
int FrameView::activeChannels() const {
    int n = 0;
    for (const auto& u : universes)
        for (auto v : u.effective) if (v != 0) ++n;
    return n;
}
std::uint8_t OwnedFrame::channel(int universe, int channel1to512) const {
    return FrameView{frame, timeSeconds, grandMaster, blackout, cueNumber, universes}
        .channel(universe, channel1to512);
}
std::uint8_t OwnedFrame::requestedChannel(int universe, int channel1to512) const {
    return FrameView{frame, timeSeconds, grandMaster, blackout, cueNumber, universes}
        .requestedChannel(universe, channel1to512);
}

void ShowEngine::bump(ChangeDomain domain) {
    switch (domain) {
        case ChangeDomain::Patch: ++versions_.patch; break;
        case ChangeDomain::Programmer: ++versions_.programmer; break;
        case ChangeDomain::CueList: ++versions_.cueList; break;
        case ChangeDomain::Playback: ++versions_.playback; break;
        case ChangeDomain::Effects: ++versions_.effects; break;
        case ChangeDomain::Master: ++versions_.master; break;
        case ChangeDomain::Director: ++versions_.director; break;
        case ChangeDomain::Frame: ++versions_.frame; break;
        case ChangeDomain::Park: ++versions_.park; break;
        case ChangeDomain::Highlight: ++versions_.highlight; break;
        case ChangeDomain::FxSnapshot: ++versions_.fxSnapshot; break;
        case ChangeDomain::Sneak: ++versions_.sneak; break;
        case ChangeDomain::Blind: ++versions_.blind; break;
        case ChangeDomain::AlignFan: ++versions_.alignFan; break;
        case ChangeDomain::Home: ++versions_.home; break;
        case ChangeDomain::Clone: ++versions_.clone; break;
        case ChangeDomain::Progdata: ++versions_.progdata; break;
        case ChangeDomain::Attrdata: ++versions_.attrdata; break;
        case ChangeDomain::Paldata: ++versions_.paldata; break;
        case ChangeDomain::Macrodata: ++versions_.macrodata; break;
        case ChangeDomain::Teachdata: ++versions_.teachdata; break;
        case ChangeDomain::Userdata: ++versions_.userdata; break;
        case ChangeDomain::Tcdata: ++versions_.tcdata; break;
        case ChangeDomain::Beatdata: ++versions_.beatdata; break;
        case ChangeDomain::Cmddata: ++versions_.cmddata; break;
        case ChangeDomain::None: return;
    }
    if (changeCallback_)
        changeCallback_(static_cast<std::uint32_t>(domain), versions_);
}

// ---------------------------------------------------------------- lifecycle
ShowEngine::ShowEngine()
    : mlpInput_(ai::kDirectorInputDim, 0.0),
      homeDefaults_(home::Engine::defaultHomes()) {
    teachdataResetState();
    userdataResetState();
    tcdataResetState();
    beatdataResetState();
    cmddataResetState();
    rebuild();
    registerAiHooks();
}
ShowEngine::ShowEngine(const ShowEngine& other) { copyStateFrom(other); }
ShowEngine& ShowEngine::operator=(const ShowEngine& other) {
    if (this != &other) copyStateFrom(other);
    return *this;
}
ShowEngine::ShowEngine(ShowEngine&& other) { copyStateFrom(other); }
ShowEngine& ShowEngine::operator=(ShowEngine&& other) {
    if (this != &other) copyStateFrom(other);
    return *this;
}
void ShowEngine::copyStateFrom(const ShowEngine& o) {
    project_ = o.project_;
    executorOutput_ = o.executorOutput_;
    effects_ = o.effects_;
    effectShadow_ = o.effectShadow_;
    dmxMirror_ = o.dmxMirror_;
    mlp_ = o.mlp_;
    ruleDirector_ = o.ruleDirector_;
    safety_ = o.safety_;
    profiles_ = o.profiles_;
    time_ = o.time_; frame_ = o.frame_;
    grandMaster_ = o.grandMaster_; blackout_ = o.blackout_;
    executorStateLastDropped_ = o.executorStateLastDropped_;
    executorRestoreError_ = o.executorRestoreError_;
    cueLevel_ = o.cueLevel_;
    currentCueIndex_ = o.currentCueIndex_;
    transitionStart_ = o.transitionStart_;
    transitionFade_ = o.transitionFade_;
    transitionDelay_ = o.transitionDelay_;
    audio_ = o.audio_;
    director_ = o.director_;
    ledWall_ = o.ledWall_;
    stagePositions_ = o.stagePositions_;
    parkEntries_ = o.parkEntries_;
    highlightMode_ = o.highlightMode_;
    highlightSelection_ = o.highlightSelection_;
    highlightStep_ = o.highlightStep_;
    highlightLevel_ = o.highlightLevel_;
    highlightOthers_ = o.highlightOthers_;
    fxSnapshotEntries_ = o.fxSnapshotEntries_;
    fxSnapshotSource_ = o.fxSnapshotSource_;
    fxSnapshotPhase_ = o.fxSnapshotPhase_;
    sneakPhase_ = o.sneakPhase_;
    sneakTargets_ = o.sneakTargets_;
    sneakScope_ = o.sneakScope_;
    sneakCurve_ = o.sneakCurve_;
    sneakDuration_ = o.sneakDuration_;
    sneakStagger_ = o.sneakStagger_;
    sneakStartTime_ = o.sneakStartTime_;
    sneakFrozenElapsed_ = o.sneakFrozenElapsed_;
    sneakEntries_ = o.sneakEntries_;
    sneakUndo_ = o.sneakUndo_;
    sneakRedo_ = o.sneakRedo_;
    blindCaptured_ = o.blindCaptured_;
    blindStrategy_ = o.blindStrategy_;
    blindEntries_ = o.blindEntries_;
    blindResolutions_ = o.blindResolutions_;
    blindUndo_ = o.blindUndo_;
    blindRedo_ = o.blindRedo_;
    alignFanCaptured_ = o.alignFanCaptured_;
    alignFanAttribute_ = o.alignFanAttribute_;
    alignFanOp_ = o.alignFanOp_;
    alignFanOpA_ = o.alignFanOpA_; alignFanOpB_ = o.alignFanOpB_;
    alignFanOpSeed_ = o.alignFanOpSeed_;
    alignFanEntries_ = o.alignFanEntries_;
    alignFanUndo_ = o.alignFanUndo_;
    alignFanRedo_ = o.alignFanRedo_;
    homeDefaults_ = o.homeDefaults_;
    homeCaptured_ = o.homeCaptured_;
    homeHasPreview_ = o.homeHasPreview_;
    homeSelection_ = o.homeSelection_;
    homeScope_ = o.homeScope_;
    homeEntries_ = o.homeEntries_;
    homeUndo_ = o.homeUndo_;
    homeRedo_ = o.homeRedo_;
    cloneCaptured_ = o.cloneCaptured_;
    cloneHasPreview_ = o.cloneHasPreview_;
    cloneSource_ = o.cloneSource_;
    cloneTargets_ = o.cloneTargets_;
    cloneScope_ = o.cloneScope_;
    cloneMode_ = o.cloneMode_;
    cloneEntries_ = o.cloneEntries_;
    cloneUndo_ = o.cloneUndo_;
    cloneRedo_ = o.cloneRedo_;
    progdataProfile_ = o.progdataProfile_;
    progdataGroupQuery_ = o.progdataGroupQuery_;
    progdataSelectionQuery_ = o.progdataSelectionQuery_;
    progdataGroupFixture_ = o.progdataGroupFixture_;
    progdataSelectionFixture_ = o.progdataSelectionFixture_;
    progdataGroupMin_ = o.progdataGroupMin_;
    progdataSelectionMin_ = o.progdataSelectionMin_;
    progdataGroupMax_ = o.progdataGroupMax_;
    progdataSelectionMax_ = o.progdataSelectionMax_;
    progdataGroupSort_ = o.progdataGroupSort_;
    progdataSelectionSort_ = o.progdataSelectionSort_;
    progdataGroupDesc_ = o.progdataGroupDesc_;
    progdataSelectionDesc_ = o.progdataSelectionDesc_;
    progdataCaptured_ = o.progdataCaptured_;
    progdataHasPreview_ = o.progdataHasPreview_;
    progdataEntries_ = o.progdataEntries_;
    progdataUndo_ = o.progdataUndo_;
    progdataRedo_ = o.progdataRedo_;
    progdataSessionUndo_ = o.progdataSessionUndo_;
    progdataSessionRedo_ = o.progdataSessionRedo_;
    attrdataProfile_ = o.attrdataProfile_;
    attrdataAttrQuery_ = o.attrdataAttrQuery_;
    attrdataColorQuery_ = o.attrdataColorQuery_;
    attrdataPresetQuery_ = o.attrdataPresetQuery_;
    attrdataKindIdx_ = o.attrdataKindIdx_;
    attrdataSortIdx_ = o.attrdataSortIdx_;
    attrdataAttrDesc_ = o.attrdataAttrDesc_;
    attrdataColorDesc_ = o.attrdataColorDesc_;
    attrdataPresetDesc_ = o.attrdataPresetDesc_;
    attrdataCaptured_ = o.attrdataCaptured_;
    attrdataHasPreview_ = o.attrdataHasPreview_;
    attrdataSelection_ = o.attrdataSelection_;
    attrdataEntries_ = o.attrdataEntries_;
    attrdataUndo_ = o.attrdataUndo_;
    attrdataRedo_ = o.attrdataRedo_;
    attrdataSessionUndo_ = o.attrdataSessionUndo_;
    attrdataSessionRedo_ = o.attrdataSessionRedo_;
    paldataProfile_ = o.paldataProfile_;
    paldataFilter_ = o.paldataFilter_;
    paldataBatch_ = o.paldataBatch_;
    paldataImportResult_ = o.paldataImportResult_;
    paldataProposal_ = o.paldataProposal_;
    paldataPreviewText_ = o.paldataPreviewText_;
    paldataReportText_ = o.paldataReportText_;
    paldataCaptured_ = o.paldataCaptured_;
    paldataHasPreview_ = o.paldataHasPreview_;
    paldataSelection_ = o.paldataSelection_;
    paldataPaletteId_ = o.paldataPaletteId_;
    paldataOffset_ = o.paldataOffset_;
    paldataSpread_ = o.paldataSpread_;
    paldataReverse_ = o.paldataReverse_;
    paldataEntries_ = o.paldataEntries_;
    paldataUndo_ = o.paldataUndo_;
    paldataRedo_ = o.paldataRedo_;
    paldataSessionUndo_ = o.paldataSessionUndo_;
    paldataSessionRedo_ = o.paldataSessionRedo_;
    macrodataCopyStateFrom(o);
    teachdataCopyStateFrom(o);
    userdataCopyStateFrom(o);
    tcdataCopyStateFrom(o);
    beatdataCopyStateFrom(o);
    cmddataCopyStateFrom(o);
    mlpInput_ = o.mlpInput_;
    cueFromValues_ = o.cueFromValues_;
    cueFromPresent_ = o.cueFromPresent_;
    aiHooks_ = AiHookRegistry{};  // proposals/closures belong to the source
    rebuild();                    // re-derives flat tables + frame buffers
    registerAiHooks();            // hooks must capture THIS engine
    versions_ = o.versions_;      // a copy is not a change
    changeCallback_ = nullptr;    // callbacks belong to the source owner
}

ShowEngine ShowEngine::createDemoShow() {
    ShowEngine e;
    e.loadProject(core::Project::demoShow());
    // A running pan phaser on the spots so the demo visibly moves; wash and
    // front channels stay purely cue/programmer driven.
    core::EffectInstance fx;
    fx.id = 1; fx.name = "Spot pan sweep"; fx.attribute = "PAN";
    fx.fixtureIds = {21, 22, 23, 24};
    fx.phaser.waveform = core::Waveform::Sine;
    fx.phaser.speedHz = 0.25; fx.phaser.amplitude = 0.3; fx.phaser.offset = 0.5;
    fx.phaser.phaseSpread = 1.0;
    e.addEffect(fx);
    return e;
}

ShowEngine ShowEngine::createSyntheticShow(int fixtureCount) {
    ShowEngine e;
    core::Project p;
    p.name = "Synthetic " + std::to_string(fixtureCount);
    p.patch.addProfile(core::makeMovingHeadProfile());
    constexpr int kPerUniverse = 46;  // 46 * 11ch footprint = 506 <= 512
    std::vector<core::FixtureInstance> fixtures;
    fixtures.reserve(static_cast<std::size_t>(std::max(0, fixtureCount)));
    for (int i = 0; i < fixtureCount; ++i) {
        const int universe = 1 + i / kPerUniverse;
        const int address = 1 + (i % kPerUniverse) * 11;
        fixtures.push_back({i + 1, "Spot " + std::to_string(i + 1),
                            "generic-spot", "standard", universe, address});
    }
    p.patch.patchBatch(fixtures);
    p.patch.clearHistory();
    core::Sequence& seq = p.console.sequence(1);
    seq.name = "Main"; seq.tracking = true;
    core::Cue c1; c1.number = 1; c1.name = "Red"; c1.fadeIn = 1.0;
    core::Cue c2; c2.number = 2; c2.name = "Blue"; c2.fadeIn = 1.0;
    for (int i = 1; i <= fixtureCount; ++i) {
        c1.values[i] = {{"DIMMER", 0.8}, {"RED", 1.0}, {"PAN", 0.5}, {"TILT", 0.5}};
        c2.values[i] = {{"DIMMER", 1.0}, {"BLUE", 1.0}, {"PAN", 0.7}};
    }
    seq.addCue(c1); seq.addCue(c2);
    p.console.activeSequenceId = 1;
    e.loadProject(std::move(p));
    core::EffectInstance fx;
    fx.id = 1; fx.name = "Pan chase"; fx.attribute = "PAN";
    fx.fixtureIds.reserve(static_cast<std::size_t>(std::max(0, fixtureCount)));
    for (int i = 1; i <= fixtureCount; ++i) fx.fixtureIds.push_back(i);
    fx.phaser.speedHz = 0.5; fx.phaser.amplitude = 0.35; fx.phaser.offset = 0.5;
    e.addEffect(fx);
    return e;
}

void ShowEngine::loadProject(core::Project project) {
    executorOutput_ = ExecutorOutput{};
    project_ = std::move(project);
    effects_.clear();
    effectShadow_.clear();
    currentCueIndex_ = -1;
    transitionStart_ = time_; transitionFade_ = 0; transitionDelay_ = 0;
    cueFromValues_.clear(); cueFromPresent_.clear();
    stagePositions_.clear();
    parkEntries_.clear();  // restored from executorState below if present
    fxSnapshotEntries_.clear();  // same: SHOWEXEC fx-snapshot lines
    fxSnapshotSource_.clear();
    fxSnapshotPhase_ = 0.0;
    // Highlight is a temporary focusing tool: never persisted, and a
    // loaded show always starts un-highlighted (like blackout/flash).
    highlightMode_ = HighlightMode::Off;
    highlightSelection_.clear();
    highlightStep_ = -1;
    highlightLevel_ = 1.0;
    highlightOthers_ = 0.15;
    // Sneak is a live transition, never persisted: a loaded show
    // starts with no sneak and no sneak undo history.
    sneakPhase_ = SneakPhase::Idle;
    sneakTargets_.clear();
    sneakEntries_.clear();
    sneakUndo_.clear();
    sneakRedo_.clear();
    sneakFrozenElapsed_ = 0.0;
    // Blind session is work in progress, never persisted: a loaded
    // show starts with no session and no blind undo history.
    blindCaptured_ = false;
    blindEntries_.clear();
    blindResolutions_.clear();
    blindUndo_.clear();
    blindRedo_.clear();
    // Align/fan session likewise: work in progress, never persisted.
    alignFanCaptured_ = false;
    alignFanAttribute_.clear(); alignFanOp_.clear();
    alignFanEntries_.clear();
    alignFanUndo_.clear();
    alignFanRedo_.clear();
    // Home session work in progress, never persisted; the default
    // registry resets to desk defaults, then SHOWEXEC import below
    // restores persisted defaults when the show carries them.
    homeDefaults_ = home::Engine::defaultHomes();
    homeCaptured_ = false;
    homeHasPreview_ = false;
    homeSelection_.clear();
    homeEntries_.clear();
    homeUndo_.clear();
    homeRedo_.clear();
    // Clone session likewise: never persisted.
    cloneCaptured_ = false;
    cloneHasPreview_ = false;
    cloneSource_ = 0;
    cloneTargets_.clear();
    cloneEntries_.clear();
    cloneUndo_.clear();
    cloneRedo_.clear();
    // Progdata profile resets to the empty default, then SHOWEXEC
    // import below restores the persisted profile when present;
    // session/search/history never carry over a load.
    progdataProfile_ = progdata::Profile{};
    progdataGroupQuery_.clear();
    progdataSelectionQuery_.clear();
    progdataGroupFixture_ = progdataSelectionFixture_ = -1;
    progdataGroupMin_ = progdataSelectionMin_ = -1;
    progdataGroupMax_ = progdataSelectionMax_ = -1;
    progdataGroupSort_ = progdataSelectionSort_ = 1;
    progdataGroupDesc_ = progdataSelectionDesc_ = false;
    progdataCaptured_ = false;
    progdataHasPreview_ = false;
    progdataEntries_.clear();
    progdataUndo_.clear();
    progdataRedo_.clear();
    progdataSessionUndo_.clear();
    progdataSessionRedo_.clear();
    // Attrdata profile resets to the empty default, then SHOWEXEC
    // import below restores the persisted profile when present;
    // session/search/history never carry over a load.
    attrdataProfile_ = AttrdataProfile{};
    attrdataAttrQuery_.clear();
    attrdataColorQuery_.clear();
    attrdataPresetQuery_.clear();
    attrdataKindIdx_ = -1;
    attrdataSortIdx_ = 1;
    attrdataAttrDesc_ = attrdataColorDesc_ = attrdataPresetDesc_ = false;
    attrdataCaptured_ = false;
    attrdataHasPreview_ = false;
    attrdataSelection_.clear();
    attrdataEntries_.clear();
    attrdataUndo_.clear();
    attrdataRedo_.clear();
    attrdataSessionUndo_.clear();
    attrdataSessionRedo_.clear();
    // Paldata profile resets to the empty default, then SHOWEXEC
    // import below restores the persisted profile when present;
    // session/search/history/transients never carry over a load.
    paldataProfile_ = PaldataProfile{};
    paldataFilter_ = paldata::Filter{"", {}, paldata::SortBy::Name, false};
    paldataBatch_ = paldata::BatchResult{};
    paldataImportResult_ = paldata::ImportResult{};
    paldataProposal_ = paldata::PaletteProposal{};
    paldataPreviewText_.clear();
    paldataReportText_.clear();
    paldataCaptured_ = false;
    paldataHasPreview_ = false;
    paldataSelection_.clear();
    paldataPaletteId_.clear();
    paldataOffset_ = 0.0;
    paldataSpread_ = 1.0;
    paldataReverse_ = false;
    paldataEntries_.clear();
    paldataUndo_.clear();
    paldataRedo_.clear();
    paldataSessionUndo_.clear();
    paldataSessionRedo_.clear();
    // Macrodata profile+live reset, then SHOWEXEC import restores
    // them when present; session/search/history never carry over.
    macrodataResetState();
    // Teachdata profile+live reset, then SHOWEXEC import
    // restores them when present; session/search/history and
    // intent preview never carry over a load.
    teachdataResetState();
    // Userdata profile+live reset, then SHOWEXEC import restores
    // them when present; session/search/history/proposal never
    // carry over a load, no login/auth is performed.
    userdataResetState();
    // Tcdata profile+live reset, then SHOWEXEC import restores
    // them when present; session/search/history/proposal never
    // carry over a load, no clock/source/device is read.
    tcdataResetState();
    // Beatdata profile+live reset, then SHOWEXEC import
    // restores them when present; session/search/history/
    // proposal never carry over a load, no audio device/file
    // is read or analysed.
    beatdataResetState();
    // Cmddata profile+live reset, then SHOWEXEC import
    // restores them when present; session/search/history/
    // proposal never carry over a load, no line is executed.
    cmddataResetState();
    director_.enabled = false;
    executorRestoreError_.clear();
    executorStateLastDropped_ = 0;
    rebuild();  // syncs executor patch/slots before any state restore
    if (!project_.executorState.empty()) {
        if (auto status = executorStateDeserialize(project_.executorState);
            !status)
            executorRestoreError_ = status.error;
    }
}

const core::Sequence* ShowEngine::activeSequence() const {
    auto it = project_.console.sequences.find(project_.console.activeSequenceId);
    return it == project_.console.sequences.end() ? nullptr : &it->second;
}
core::Sequence& ShowEngine::activeSequenceRef() {
    return project_.console.sequence(project_.console.activeSequenceId);
}

// ---------------------------------------------------------------- rebuild
playback2::Status ShowEngine::executorStatus(playback2::Status status) {
    if (status) bump(ChangeDomain::Playback);
    return status;
}

void ShowEngine::syncExecutorLayer() {
    executorOutput_.patch() = project_.patch;
    executorOutput_.rebuild();
    executorSlotForShowSlot_.assign(slots_.size(), -1);
    for (std::size_t es = 0; es < executorOutput_.slotCount(); ++es) {
        ExecutorOutput::SlotIdentity identity;
        if (!executorOutput_.slotIdentity(es, identity)) continue;
        const int showSlot = slotIndex(identity.fixtureId, identity.attribute);
        if (showSlot >= 0)
            executorSlotForShowSlot_[static_cast<std::size_t>(showSlot)] =
                static_cast<int>(es);
    }
    executorValues_.assign(executorOutput_.slotCount(), 0.0);
    executorPresent_.assign(executorOutput_.slotCount(), 0);
}

playback2::Status ShowEngine::storeExecutorCue(
    int sequenceId, double cueNumber, std::string name,
    const std::vector<ExecutorOutput::AttrValue>& values, double fadeIn) {
    return executorStatus(executorOutput_.storeCue(
        sequenceId, cueNumber, std::move(name), values, fadeIn));
}
playback2::Status ShowEngine::storeExecutorCue(
    int sequenceId, double cueNumber, std::string name,
    const std::vector<ExecutorOutput::AttrValue>& values,
    playback2::CueTiming timing) {
    return executorStatus(executorOutput_.storeCue(
        sequenceId, cueNumber, std::move(name), values, std::move(timing)));
}
playback2::Status ShowEngine::assignExecutor(
    int page, int slot, int sequenceId, std::string name, int priority) {
    return executorStatus(executorOutput_.assignExecutor(
        page, slot, sequenceId, std::move(name), priority));
}
playback2::Status ShowEngine::assignExecutorConfig(
    playback2::ExecutorConfig config) {
    return executorStatus(executorOutput_.assignExecutorConfig(std::move(config)));
}

std::size_t ShowEngine::executorCount() const {
    return executorOutput_.executorCount();
}
std::size_t ShowEngine::activeExecutorCount() const {
    return executorOutput_.activeExecutorCount(time_);
}
std::vector<playback2::ExecutorView> ShowEngine::executorViews() const {
    return executorOutput_.executorViews(time_);
}
std::optional<playback2::ExecutorView> ShowEngine::executorView(
    int page, int slot) const {
    return executorOutput_.executorView(page, slot, time_);
}
std::string ShowEngine::executorExplain(
    int fixtureId, const std::string& attribute) const {
    return executorOutput_.explain(fixtureId, attribute, time_);
}
const ExecutorOutput& ShowEngine::executorOutput() const {
    return executorOutput_;
}

playback2::Status ShowEngine::setGroupMaster(int groupId, double value) {
    playback2::Status status = executorOutput_.setGroupMaster(groupId, value);
    if (status) bump(ChangeDomain::Master);
    return status;
}
playback2::Status ShowEngine::setGroupPositionMaster(int groupId, double value) {
    playback2::Status status =
        executorOutput_.setGroupPositionMaster(groupId, value);
    if (status) bump(ChangeDomain::Master);
    return status;
}
double ShowEngine::groupMaster(int groupId) const {
    return executorOutput_.groupMaster(groupId);
}
double ShowEngine::groupPositionMaster(int groupId) const {
    return executorOutput_.groupPositionMaster(groupId);
}

playback2::Status ShowEngine::importProjectSequence(
    int sequenceId, int page, int slot, int priority) {
    const auto found = project_.console.sequences.find(sequenceId);
    if (found == project_.console.sequences.end())
        return playback2::Status::fail(
            "project sequence not found: " + std::to_string(sequenceId));

    const core::Sequence& source = found->second;
    playback2::Sequence sequence;
    sequence.id = source.id;
    sequence.name = source.name;
    sequence.tracking = source.tracking;
    sequence.cues.reserve(source.cues().size());

    for (const core::Cue& sourceCue : source.cues()) {
        std::vector<ExecutorOutput::AttrValue> values;
        for (const auto& [fixtureId, attributes] : sourceCue.values)
            for (const auto& [attribute, value] : attributes)
                values.push_back({fixtureId, attribute, value});

        playback2::Cue cue;
        cue.number = static_cast<double>(sourceCue.number);
        cue.name = sourceCue.name;
        playback2::Status status = executorOutput_.makeValues(values, cue.values);
        if (!status) return status;

        cue.timing.delayIn = sourceCue.delay;
        cue.timing.fadeIn = sourceCue.fadeIn;
        cue.timing.fadeOut = sourceCue.fadeOut;
        cue.timing.trigger = sourceCue.follow
            ? playback2::TriggerMode::Follow : playback2::TriggerMode::Go;
        cue.timing.followTime = sourceCue.follow
            ? sourceCue.followTime : -1.0;
        sequence.cues.push_back(std::move(cue));
    }

    const std::string executorName = sequence.name;
    playback2::Status status =
        executorOutput_.playback().addSequence(std::move(sequence));
    if (!status) return status;
    bump(ChangeDomain::Playback);
    return executorStatus(executorOutput_.assignExecutor(
        page, slot, sequenceId, executorName, priority));
}

playback2::Status ShowEngine::importProjectExecutors() {
    std::vector<int> importedSequences;
    for (const core::Executor& executor :
         project_.console.executors.executors()) {
        if (executor.sequenceId == 0) continue;
        if (std::find(importedSequences.begin(), importedSequences.end(),
                      executor.sequenceId) == importedSequences.end()) {
            playback2::Status status = importProjectSequence(
                executor.sequenceId, executor.page, executor.id, 0);
            if (!status) return status;
            importedSequences.push_back(executor.sequenceId);
        }
        playback2::Status status = executorStatus(executorOutput_.assignExecutor(
            executor.page, executor.id, executor.sequenceId, executor.name, 0));
        if (!status) return status;
        status = executorSetFader(executor.page, executor.id, executor.fader);
        if (!status) return status;
        if (executor.flash) {
            status = executorSetFlash(executor.page, executor.id, true);
            if (!status) return status;
        }
    }
    bump(ChangeDomain::Playback);
    return playback2::Status::success();
}

// ------------------------------------------------------- executor persistence
std::string ShowEngine::executorStateSerialize() const {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", grandMaster_);
    std::string out = std::string("LUMEN-SHOWEXEC 1\ngrandmaster ") + buf +
                      "\n" + executorOutput_.serializeState();
    // Park entries, identity-based (fixture + attribute, never slot
    // index). Old readers without park support would reject these
    // lines inside EXECSTATE, so they live after execstate-end.
    for (const auto& [key, e] : parkEntries_) {
        char vbuf[64];
        std::snprintf(vbuf, sizeof vbuf, "%.17g", e.value);
        out += "park " + std::to_string(e.fixtureId) + " " + e.attribute +
               " " + vbuf + " " + e.source + "\n";
    }
    // Fx-snapshot entries, identity-based like park, after park lines.
    // Absent entirely when no snapshot is adopted, so codecs written
    // without a snapshot are byte-identical to the pre-snapshot format.
    for (const auto& [key, e] : fxSnapshotEntries_) {
        char vbuf[64], pbuf[64];
        std::snprintf(vbuf, sizeof vbuf, "%.17g", e.value);
        std::snprintf(pbuf, sizeof pbuf, "%.17g", fxSnapshotPhase_);
        out += "fxsnapshot " + std::to_string(e.fixtureId) + " " +
               e.attribute + " " + vbuf + " " + fxSnapshotSource_ + " " +
               pbuf + "\n";
    }
    // Home default registry, persisted (session is not): marker line
    // distinguishes an intentionally empty registry from an old
    // codec without defaults (which resets to desk defaults).
    out += "homedefaults 1\n";
    for (const auto& [attr, v] : homeDefaults_) {
        char vbuf[64];
        std::snprintf(vbuf, sizeof vbuf, "%.17g", v);
        out += "homedefault " + attr + " " + vbuf + "\n";
    }
    // Progdata profile, persisted (session/search/history are not):
    // marker + one hex line carrying the canonical LUMEN-PROGDATA
    // codec, so names/ids can never inject SHOWEXEC lines. The
    // marker distinguishes an intentionally empty profile from an
    // old codec without progdata (which loads the empty default).
    out += "progdata 1\n";
    const auto progdataEncoded = progdata::encode_profile(progdataProfile_);
    out += "progdata-profile " +
           progdataHexEncode(progdataEncoded.ok ? progdataEncoded.data
                                                : std::string()) +
           "\n";
    // Attrdata profile, persisted (session/search/history are
    // not): marker + one hex line carrying the canonical full
    // snapshot (name/registry/colors/presets/templates), so
    // names/ids can never inject SHOWEXEC lines. The marker
    // distinguishes an intentionally empty profile from an old
    // codec without attrdata (which loads the empty default).
    out += "attrdata 1\n";
    out += "attrdata-profile " +
           progdataHexEncode(attrdataSnapshotEncode(attrdataProfile_)) +
           "\n";
    // Paldata profile, persisted (session/search/history and
    // batch/import/report/proposal transients are not): marker +
    // one hex line carrying the canonical full snapshot
    // (name/registry/templates/teach/saved searches).
    out += "paldata 1\n";
    out += "paldata-profile " +
           progdataHexEncode(paldataSnapshotEncode(paldataProfile_)) +
           "\n";
    // Macrodata profile + inert live library, persisted (session/
    // search/history/transients are not; macros never executed).
    out += "macrodata 1\n";
    out += "macrodata-profile " +
           progdataHexEncode(macrodataSnapshotEncode()) + "\n";
    // Teachdata profile + inert live library, persisted
    // (session/search/history/intent transients are not; no
    // inference or intent is ever executed).
    out += "teachdata 1\n";
    out += "teachdata-profile " +
           progdataHexEncode(teachdataSnapshotEncode()) + "\n";
    // Userdata profile + inert live library, persisted (session/
    // search/history/proposal transients are not; no login/auth,
    // no credential, no current operator/locale/theme set).
    out += "userdata 1\n";
    out += "userdata-profile " +
           progdataHexEncode(userdataSnapshotEncode()) + "\n";
    // Tcdata profile + inert timecode-library catalog, persisted
    // (session/search/history/proposal transients are not; no
    // clock/source/device, enabled cues fire nothing).
    out += "tcdata 1\n";
    out += "tcdata-profile " +
           progdataHexEncode(tcdataSnapshotEncode()) + "\n";
    // Beatdata profile + inert beat-library catalog, persisted
    // (session/search/history/proposal transients are not; no
    // audio device/file/playback).
    out += "beatdata 1\n";
    out += "beatdata-profile " +
           progdataHexEncode(beatdataSnapshotEncode()) + "\n";
    // Cmddata profile + inert command-library, persisted
    // (session/search/history/proposal transients are not;
    // no line executed, no credential stored).
    out += "cmddata 1\n";
    out += "cmddata-profile " +
           progdataHexEncode(cmddataSnapshotEncode()) + "\n";
    return out;
}

playback2::Status ShowEngine::executorStateDeserialize(
    const std::string& text) {
    // Serialized codecs always end with a newline; a missing
    // final newline means truncation mid-line, refused
    // atomically instead of loading a valid-looking prefix.
    if (text.empty() || text.back() != '\n')
        return playback2::Status::fail("truncated SHOWEXEC codec");
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line != "LUMEN-SHOWEXEC 1")
        return playback2::Status::fail("expected 'LUMEN-SHOWEXEC 1'");
    double grandMaster = 1.0;
    bool haveGrandMaster = false;
    std::string rest;
    std::vector<ParkEntry> parkCandidates;
    std::vector<FxSnapshotEntry> fxCandidates;
    std::map<std::string, double> homeCandidates;
    bool haveHomeDefaults = false;
    progdata::Profile progdataCandidate;
    bool haveProgdata = false, haveProgdataProfile = false;
    AttrdataProfile attrdataCandidate;
    bool haveAttrdata = false, haveAttrdataProfile = false;
    PaldataProfile paldataCandidate;
    bool havePaldata = false, havePaldataProfile = false;
    MacrodataProfile macrodataCandidate;
    std::vector<macrodata::Macro> macrodataLiveCandidate;
    bool haveMacrodata = false, haveMacrodataProfile = false;
    TeachdataProfile teachdataCandidate;
    std::vector<teachdata::Example> teachdataLiveCandidate;
    bool haveTeachdata = false, haveTeachdataProfile = false;
    UserdataProfile userdataCandidate;
    userdata::Store userdataLiveCandidate;
    bool haveUserdata = false, haveUserdataProfile = false;
    TcdataProfile tcdataCandidate;
    tcdata::CueRegistry tcdataLiveCandidate;
    bool haveTcdata = false, haveTcdataProfile = false;
    BeatdataProfile beatdataCandidate;
    beatdata::Catalog beatdataLiveCandidate;
    bool haveBeatdata = false, haveBeatdataProfile = false;
    CmddataProfile cmddataCandidate;
    cmddata::Profile cmddataLiveCandidate;
    cmddataLiveCandidate.name = "Default";
    bool haveCmddata = false, haveCmddataProfile = false;
    std::string fxSource;
    double fxPhase = 0.0;
    while (std::getline(lines, line)) {
        if (line.rfind("cmddata", 0) == 0) {
            // cmddata 1 marker + cmddata-profile <hex
            // snapshot>; strict + atomic; only a codec with no
            // cmddata lines at all (old format) loads the
            // empty default. Hex cap checked before decode.
            if (line == "cmddata 1") {
                if (haveCmddata)
                    return playback2::Status::fail(
                        "duplicate cmddata marker: " + line);
                haveCmddata = true;
                continue;
            }
            if (line.rfind("cmddata-profile ", 0) == 0) {
                if (!haveCmddata || haveCmddataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate cmddata-profile line");
                const std::string hex = line.substr(16);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !cmddataSnapshotDecode(
                        decoded, cmddataCandidate,
                        cmddataLiveCandidate))
                    return playback2::Status::fail(
                        "bad cmddata profile snapshot");
                haveCmddataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad cmddata line: " +
                                           line);
        }
        if (line.rfind("beatdata", 0) == 0) {
            // beatdata 1 marker + beatdata-profile <hex
            // snapshot>; strict + atomic; only a codec with no
            // beatdata lines at all (old format) loads the
            // empty default. Hex cap checked before decode.
            if (line == "beatdata 1") {
                if (haveBeatdata)
                    return playback2::Status::fail(
                        "duplicate beatdata marker: " + line);
                haveBeatdata = true;
                continue;
            }
            if (line.rfind("beatdata-profile ", 0) == 0) {
                if (!haveBeatdata || haveBeatdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate beatdata-profile line");
                const std::string hex = line.substr(17);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !beatdataSnapshotDecode(
                        decoded, beatdataCandidate,
                        beatdataLiveCandidate))
                    return playback2::Status::fail(
                        "bad beatdata profile snapshot");
                haveBeatdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad beatdata line: " +
                                           line);
        }
        if (line.rfind("tcdata", 0) == 0) {
            // tcdata 1 marker + tcdata-profile <hex snapshot>;
            // strict + atomic; only a codec with no tcdata lines
            // at all (old format) loads the empty default. Hex
            // cap checked before decode.
            if (line == "tcdata 1") {
                if (haveTcdata)
                    return playback2::Status::fail(
                        "duplicate tcdata marker: " + line);
                haveTcdata = true;
                continue;
            }
            if (line.rfind("tcdata-profile ", 0) == 0) {
                if (!haveTcdata || haveTcdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate tcdata-profile line");
                const std::string hex = line.substr(15);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !tcdataSnapshotDecode(
                        decoded, tcdataCandidate,
                        tcdataLiveCandidate))
                    return playback2::Status::fail(
                        "bad tcdata profile snapshot");
                haveTcdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad tcdata line: " +
                                           line);
        }
        if (line.rfind("userdata", 0) == 0) {
            // userdata 1 marker + userdata-profile <hex
            // snapshot>; strict + atomic; only a codec with no
            // userdata lines at all (old format) loads the
            // empty default. Hex cap checked before decode.
            if (line == "userdata 1") {
                if (haveUserdata)
                    return playback2::Status::fail(
                        "duplicate userdata marker: " + line);
                haveUserdata = true;
                continue;
            }
            if (line.rfind("userdata-profile ", 0) == 0) {
                if (!haveUserdata || haveUserdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate userdata-profile line");
                const std::string hex = line.substr(17);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !userdataSnapshotDecode(
                        decoded, userdataCandidate,
                        userdataLiveCandidate))
                    return playback2::Status::fail(
                        "bad userdata profile snapshot");
                haveUserdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad userdata line: " +
                                           line);
        }
        if (line.rfind("teachdata", 0) == 0) {
            // teachdata 1 marker + teachdata-profile <hex
            // snapshot>; strict + atomic; only a codec with no
            // teachdata lines at all (old format) loads the
            // empty default.
            if (line == "teachdata 1") {
                if (haveTeachdata)
                    return playback2::Status::fail(
                        "duplicate teachdata marker: " + line);
                haveTeachdata = true;
                continue;
            }
            if (line.rfind("teachdata-profile ", 0) == 0) {
                if (!haveTeachdata || haveTeachdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate teachdata-profile line");
                const std::string hex = line.substr(18);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !teachdataSnapshotDecode(
                        decoded, teachdataCandidate,
                        teachdataLiveCandidate))
                    return playback2::Status::fail(
                        "bad teachdata profile snapshot");
                haveTeachdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad teachdata line: " +
                                           line);
        }
        if (line.rfind("macrodata", 0) == 0) {
            // macrodata 1 marker + macrodata-profile <hex snapshot>;
            // strict + atomic; only a codec with no macrodata lines
            // at all (old format) loads the empty default.
            if (line == "macrodata 1") {
                if (haveMacrodata)
                    return playback2::Status::fail(
                        "duplicate macrodata marker: " + line);
                haveMacrodata = true;
                continue;
            }
            if (line.rfind("macrodata-profile ", 0) == 0) {
                if (!haveMacrodata || haveMacrodataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate macrodata-profile line");
                const std::string hex = line.substr(18);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !macrodataSnapshotDecode(
                        decoded, macrodataCandidate,
                        macrodataLiveCandidate))
                    return playback2::Status::fail(
                        "bad macrodata profile snapshot");
                haveMacrodataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad macrodata line: " + line);
        }
        if (line.rfind("paldata", 0) == 0) {
            // paldata 1 marker + paldata-profile <hex snapshot>;
            // strict + atomic; only a codec with no paldata lines
            // at all (old format) loads the empty default profile.
            if (line == "paldata 1") {
                if (havePaldata)
                    return playback2::Status::fail(
                        "duplicate paldata marker: " + line);
                havePaldata = true;
                continue;
            }
            if (line.rfind("paldata-profile ", 0) == 0) {
                if (!havePaldata || havePaldataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate paldata-profile line");
                const std::string hex = line.substr(16);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !paldataSnapshotDecode(decoded, paldataCandidate))
                    return playback2::Status::fail(
                        "bad paldata profile snapshot");
                havePaldataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad paldata line: " + line);
        }
        if (line.rfind("attrdata", 0) == 0) {
            // attrdata 1 marker + attrdata-profile <hex snapshot>;
            // strict + atomic (parse phase, nothing mutated yet).
            // A malformed marker/hex/snapshot is an error, never a
            // silent reset; only a codec with no attrdata lines at
            // all (old format) loads the empty default profile.
            if (line == "attrdata 1") {
                if (haveAttrdata)
                    return playback2::Status::fail(
                        "duplicate attrdata marker: " + line);
                haveAttrdata = true;
                continue;
            }
            if (line.rfind("attrdata-profile ", 0) == 0) {
                if (!haveAttrdata || haveAttrdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate attrdata-profile line");
                const std::string hex = line.substr(17);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded) ||
                    !attrdataSnapshotDecode(decoded, attrdataCandidate))
                    return playback2::Status::fail(
                        "bad attrdata profile snapshot");
                haveAttrdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad attrdata line: " + line);
        }
        if (line.rfind("progdata", 0) == 0) {
            // progdata 1 marker + progdata-profile <hex codec>;
            // strict + atomic (parse phase, nothing mutated yet).
            // A malformed marker/hex/codec is an error, never a
            // silent reset; only a codec with no progdata lines at
            // all (old format) loads the empty default profile.
            if (line == "progdata 1") {
                if (haveProgdata)
                    return playback2::Status::fail(
                        "duplicate progdata marker: " + line);
                haveProgdata = true;
                continue;
            }
            if (line.rfind("progdata-profile ", 0) == 0) {
                if (!haveProgdata || haveProgdataProfile)
                    return playback2::Status::fail(
                        "bad/duplicate progdata-profile line");
                const std::string hex = line.substr(17);
                std::string decoded;
                if (hex.size() > 2 * 1024 * 1024 ||
                    !progdataHexDecode(hex, decoded))
                    return playback2::Status::fail(
                        "bad progdata-profile hex");
                auto profile = progdata::decode_profile(decoded);
                if (!profile.ok ||
                    !progdataCanonicalize(profile.profile))
                    return playback2::Status::fail(
                        "bad progdata profile: " + profile.error);
                progdataCandidate = std::move(profile.profile);
                haveProgdataProfile = true;
                continue;
            }
            return playback2::Status::fail("bad progdata line: " + line);
        }
        if (line.rfind("homedefaults", 0) == 0) {
            // homedefaults 1 marker; strict + atomic (parse phase,
            // nothing mutated yet on refusal).
            if (line != "homedefaults 1" || haveHomeDefaults)
                return playback2::Status::fail(
                    "bad/duplicate homedefaults line: " + line);
            haveHomeDefaults = true;
            continue;
        }
        if (line.rfind("homedefault ", 0) == 0) {
            // homedefault <ATTR> <value 0..1>; requires the marker.
            std::istringstream in(line.substr(12));
            std::string attr, extra;
            double value = 0.0;
            if (!haveHomeDefaults || !(in >> attr >> value) ||
                (in >> extra))
                return playback2::Status::fail("bad homedefault line: " +
                                              line);
            attr = upper(attr);
            bool attrOk = !attr.empty() && attr.size() <= 64;
            for (char c : attr)
                attrOk = attrOk && ((c >= 'A' && c <= 'Z') ||
                                    (c >= '0' && c <= '9') || c == '_');
            if (!attrOk || !std::isfinite(value) || value < 0.0 ||
                value > 1.0 || homeCandidates.count(attr) ||
                homeCandidates.size() >= 256)
                return playback2::Status::fail("bad homedefault line: " +
                                              line);
            homeCandidates[attr] = value;
            continue;
        }
        if (line.rfind("fxsnapshot ", 0) == 0) {
            // fxsnapshot <fixtureId> <ATTR> <value> <source> <phase>;
            // strict + atomic, one source/phase for the whole snapshot.
            std::istringstream in(line.substr(11));
            FxSnapshotEntry e;
            std::string source, extra;
            double phase = 0.0;
            if (!(in >> e.fixtureId >> e.attribute >> e.value >> source >>
                  phase) ||
                (in >> extra) || e.fixtureId <= 0 || e.attribute.empty() ||
                !std::isfinite(e.value) || e.value < 0.0 || e.value > 1.0 ||
                !std::isfinite(phase) ||
                (source != "fx2" && source != "manual" &&
                 source != "import"))
                return playback2::Status::fail("bad fxsnapshot line: " +
                                              line);
            if (fxCandidates.empty()) {
                fxSource = source;
                fxPhase = phase;
            } else if (source != fxSource || phase != fxPhase) {
                return playback2::Status::fail(
                    "inconsistent fxsnapshot source/phase: " + line);
            }
            e.attribute = upper(e.attribute);
            for (const FxSnapshotEntry& seen : fxCandidates)
                if (seen.fixtureId == e.fixtureId &&
                    seen.attribute == e.attribute)
                    return playback2::Status::fail(
                        "duplicate fxsnapshot entry: " + line);
            fxCandidates.push_back(e);
            continue;
        }
        if (line.rfind("park ", 0) == 0) {
            // park <fixtureId> <ATTR> <value> <source>; strict + atomic.
            std::istringstream in(line.substr(5));
            ParkEntry e;
            std::string extra;
            if (!(in >> e.fixtureId >> e.attribute >> e.value >> e.source) ||
                (in >> extra) || e.fixtureId <= 0 || e.attribute.empty() ||
                !std::isfinite(e.value) ||
                (e.source != "manual" && e.source != "current" &&
                 e.source != "import"))
                return playback2::Status::fail("bad park line: " + line);
            e.attribute = upper(e.attribute);
            e.value = clamp01(e.value);
            for (const ParkEntry& seen : parkCandidates)
                if (seen.fixtureId == e.fixtureId &&
                    seen.attribute == e.attribute)
                    return playback2::Status::fail(
                        "duplicate park entry: " + line);
            parkCandidates.push_back(e);
            continue;
        }
        if (!haveGrandMaster && line.rfind("grandmaster ", 0) == 0) {
            std::istringstream in(line.substr(12));
            if (!(in >> grandMaster) || !std::isfinite(grandMaster))
                return playback2::Status::fail("bad grandmaster");
            haveGrandMaster = true;
            continue;
        }
        rest += line;
        rest += '\n';
    }
    if (haveProgdata && !haveProgdataProfile)
        return playback2::Status::fail(
            "progdata marker without profile line");
    if (haveAttrdata && !haveAttrdataProfile)
        return playback2::Status::fail(
            "attrdata marker without profile line");
    if (havePaldata && !havePaldataProfile)
        return playback2::Status::fail(
            "paldata marker without profile line");
    if (haveMacrodata && !haveMacrodataProfile)
        return playback2::Status::fail(
            "macrodata marker without profile line");
    if (haveTeachdata && !haveTeachdataProfile)
        return playback2::Status::fail(
            "teachdata marker without profile line");
    if (haveUserdata && !haveUserdataProfile)
        return playback2::Status::fail(
            "userdata marker without profile line");
    if (haveTcdata && !haveTcdataProfile)
        return playback2::Status::fail(
            "tcdata marker without profile line");
    if (haveBeatdata && !haveBeatdataProfile)
        return playback2::Status::fail(
            "beatdata marker without profile line");
    if (haveCmddata && !haveCmddataProfile)
        return playback2::Status::fail(
            "cmddata marker without profile line");
    if (!haveGrandMaster)
        return playback2::Status::fail("missing grandmaster");
    int dropped = 0;
    if (auto status = executorOutput_.deserializeState(rest, &dropped);
        !status)
        return status;  // atomic: GM/blackout untouched on error
    // Park: replace registry; entries for absent fixture/attribute are
    // dropped and counted with the executor drops (never invented).
    parkEntries_.clear();
    std::fill(parkPresent_.begin(), parkPresent_.end(), 0);
    for (ParkEntry e : parkCandidates) {
        const int s = slotIndex(e.fixtureId, e.attribute);
        if (s < 0) { ++dropped; continue; }
        e.active = true;
        parkValues_[static_cast<std::size_t>(s)] = e.value;
        parkPresent_[static_cast<std::size_t>(s)] = 1;
        parkEntries_[{e.fixtureId, e.attribute}] = e;
    }
    // Fx snapshot: replace registry (old codecs without fxsnapshot
    // lines clear any previous snapshot); absent fixture/attribute
    // entries are dropped and counted like park, never invented.
    fxSnapshotEntries_.clear();
    fxSnapshotSource_.clear();
    fxSnapshotPhase_ = 0.0;
    std::fill(fxSnapshotPresent_.begin(), fxSnapshotPresent_.end(), 0);
    for (FxSnapshotEntry e : fxCandidates) {
        const int s = slotIndex(e.fixtureId, e.attribute);
        if (s < 0) { ++dropped; continue; }
        e.active = true;
        fxSnapshotValues_[static_cast<std::size_t>(s)] = e.value;
        fxSnapshotPresent_[static_cast<std::size_t>(s)] = 1;
        fxSnapshotEntries_[{e.fixtureId, e.attribute}] = e;
    }
    if (!fxSnapshotEntries_.empty()) {
        fxSnapshotSource_ = fxSource;
        fxSnapshotPhase_ = fxPhase;
    }
    // Sneak transitions are never persisted (no codec lines): an
    // import replaces the underlying state the base was captured
    // from, so any live transition/history is cleared, not resumed.
    sneakPhase_ = SneakPhase::Idle;
    sneakTargets_.clear();
    sneakEntries_.clear();
    sneakUndo_.clear();
    sneakRedo_.clear();
    sneakFrozenElapsed_ = 0.0;
    std::fill(sneakPresent_.begin(), sneakPresent_.end(), 0);
    // Blind session likewise: import replaces the programmer the
    // base was captured from, so the session is cleared, not resumed.
    blindCaptured_ = false;
    blindEntries_.clear();
    blindResolutions_.clear();
    blindUndo_.clear();
    blindRedo_.clear();
    refreshBlindFlat();
    // Align/fan likewise: import replaces the programmer the preview
    // was computed from, so session + history are cleared.
    alignFanCaptured_ = false;
    alignFanAttribute_.clear(); alignFanOp_.clear();
    alignFanEntries_.clear();
    alignFanUndo_.clear();
    alignFanRedo_.clear();
    refreshAlignFanFlat();
    // Home defaults restore from codec (old codec without the
    // marker resets to desk defaults); session + history cleared,
    // import replaces the programmer the preview was computed from.
    homeDefaults_ = haveHomeDefaults ? homeCandidates
                                     : home::Engine::defaultHomes();
    homeCaptured_ = false;
    homeHasPreview_ = false;
    homeSelection_.clear();
    homeEntries_.clear();
    homeUndo_.clear();
    homeRedo_.clear();
    refreshHomeFlat();
    // Clone session likewise cleared, never persisted.
    cloneCaptured_ = false;
    cloneHasPreview_ = false;
    cloneSource_ = 0;
    cloneTargets_.clear();
    cloneEntries_.clear();
    cloneUndo_.clear();
    cloneRedo_.clear();
    refreshCloneFlat();
    // Progdata profile restores from codec (old codec without the
    // marker loads the empty default); session/search/history are
    // cleared, import replaces the stored data a preview used.
    progdataProfile_ = haveProgdata ? progdataCandidate
                                    : progdata::Profile{};
    progdataGroupQuery_.clear();
    progdataSelectionQuery_.clear();
    progdataGroupFixture_ = progdataSelectionFixture_ = -1;
    progdataGroupMin_ = progdataSelectionMin_ = -1;
    progdataGroupMax_ = progdataSelectionMax_ = -1;
    progdataGroupSort_ = progdataSelectionSort_ = 1;
    progdataGroupDesc_ = progdataSelectionDesc_ = false;
    progdataCaptured_ = false;
    progdataHasPreview_ = false;
    progdataEntries_.clear();
    progdataUndo_.clear();
    progdataRedo_.clear();
    progdataSessionUndo_.clear();
    progdataSessionRedo_.clear();
    refreshProgdataFlat();
    // Attrdata profile restores from codec (old codec without the
    // marker loads the empty default); session/search/history are
    // cleared, import replaces the stored data a preview used.
    attrdataProfile_ = haveAttrdata ? attrdataCandidate
                                    : AttrdataProfile{};
    attrdataAttrQuery_.clear();
    attrdataColorQuery_.clear();
    attrdataPresetQuery_.clear();
    attrdataKindIdx_ = -1;
    attrdataSortIdx_ = 1;
    attrdataAttrDesc_ = attrdataColorDesc_ = attrdataPresetDesc_ = false;
    attrdataCaptured_ = false;
    attrdataHasPreview_ = false;
    attrdataSelection_.clear();
    attrdataEntries_.clear();
    attrdataUndo_.clear();
    attrdataRedo_.clear();
    attrdataSessionUndo_.clear();
    attrdataSessionRedo_.clear();
    refreshAttrdataFlat();
    // Paldata profile restores from codec (old codec without the
    // marker loads the empty default); session/search/history and
    // transients are cleared.
    paldataProfile_ = havePaldata ? paldataCandidate
                                  : PaldataProfile{};
    paldataFilter_ = paldata::Filter{"", {}, paldata::SortBy::Name, false};
    paldataBatch_ = paldata::BatchResult{};
    paldataImportResult_ = paldata::ImportResult{};
    paldataProposal_ = paldata::PaletteProposal{};
    paldataPreviewText_.clear();
    paldataReportText_.clear();
    paldataCaptured_ = false;
    paldataHasPreview_ = false;
    paldataSelection_.clear();
    paldataPaletteId_.clear();
    paldataOffset_ = 0.0;
    paldataSpread_ = 1.0;
    paldataReverse_ = false;
    paldataEntries_.clear();
    paldataUndo_.clear();
    paldataRedo_.clear();
    paldataSessionUndo_.clear();
    paldataSessionRedo_.clear();
    refreshPaldataFlat();
    // Macrodata profile+live restore (old codec = empty default);
    // session/search/history/transients cleared, nothing executed.
    if (haveMacrodata)
        macrodataRestoreState(std::move(macrodataCandidate),
                              std::move(macrodataLiveCandidate));
    else
        macrodataResetState();
    // Teachdata profile+live restore (old codec = empty
    // default); session/search/history/intent cleared.
    if (haveTeachdata)
        teachdataRestoreState(std::move(teachdataCandidate),
                              std::move(teachdataLiveCandidate));
    else
        teachdataResetState();
    // Userdata profile+live restore (old codec = empty
    // default); session/search/history/proposal cleared.
    if (haveUserdata)
        userdataRestoreState(std::move(userdataCandidate),
                             std::move(userdataLiveCandidate));
    else
        userdataResetState();
    // Tcdata profile+live restore (old codec = empty default);
    // session/search/history/proposal cleared, nothing fired.
    if (haveTcdata)
        tcdataRestoreState(std::move(tcdataCandidate),
                           std::move(tcdataLiveCandidate));
    else
        tcdataResetState();
    // Beatdata profile+live restore (old codec = empty
    // default); session/search/history/proposal cleared,
    // nothing analysed or played.
    if (haveBeatdata)
        beatdataRestoreState(std::move(beatdataCandidate),
                             std::move(beatdataLiveCandidate));
    else
        beatdataResetState();
    // Cmddata profile+live restore (old codec = empty
    // default); session/search/history/proposal cleared,
    // nothing executed.
    if (haveCmddata)
        cmddataRestoreState(std::move(cmddataCandidate),
                            std::move(cmddataLiveCandidate));
    else
        cmddataResetState();
    executorStateLastDropped_ = dropped;
    grandMaster_ = std::clamp(grandMaster, 0.0, 1.0);
    blackout_ = false;  // never restore a blackout from a show file
    bump(ChangeDomain::Playback);
    bump(ChangeDomain::Master);
    bump(ChangeDomain::Park);
    bump(ChangeDomain::FxSnapshot);
    bump(ChangeDomain::Sneak);
    bump(ChangeDomain::Blind);
    bump(ChangeDomain::AlignFan);
    bump(ChangeDomain::Home);
    bump(ChangeDomain::Clone);
    bump(ChangeDomain::Progdata);
    bump(ChangeDomain::Attrdata);
    bump(ChangeDomain::Paldata);
    bump(ChangeDomain::Macrodata);
    bump(ChangeDomain::Teachdata);
    bump(ChangeDomain::Userdata);
    bump(ChangeDomain::Tcdata);
    bump(ChangeDomain::Beatdata);
    bump(ChangeDomain::Cmddata);
    return playback2::Status::success();
}

playback2::Status ShowEngine::saveShowFile(const std::string& path) {
    if (path.empty())
        return playback2::Status::fail("empty show path");
    if (sneakRunning())
        return playback2::Status::fail(
            "sneak transition in progress: complete or cancel before "
            "saving (a transition is never saved as a final state)");
    if (alignFanCaptured_) {
        const AlignFanState af = alignFanState();
        if ((af.hasPreview && af.changedCount > 0) || af.hasPhase)
            return playback2::Status::fail(
                "align/fan preview not applied: apply, send phase or "
                "clear before saving (a session in progress is never "
                "saved as a final state)");
    }
    if (blindCaptured_ && blindState().diffCount > 0)
        return playback2::Status::fail(
            "blind session has unapplied changes: apply or discard "
            "before saving (a blind session in progress is never "
            "saved as a final state)");
    if (homeCaptured_ && homeHasPreview_ &&
        homeState().changedCount > 0)
        return playback2::Status::fail(
            "home preview not applied: apply or clear before saving "
            "(a session in progress is never saved as a final state; "
            "home defaults themselves persist)");
    if (cloneCaptured_ && cloneHasPreview_ &&
        cloneState().changedCount > 0)
        return playback2::Status::fail(
            "clone preview not applied: apply or clear before saving "
            "(a session in progress is never saved as a final state)");
    if (progdataCaptured_ && progdataHasPreview_ &&
        progdataState().changedCount > 0)
        return playback2::Status::fail(
            "progdata preview not applied: apply or clear before "
            "saving (a session in progress is never saved as a "
            "final state; the progdata profile itself persists)");
    if (attrdataCaptured_ && attrdataHasPreview_ &&
        attrdataState().changedCount > 0)
        return playback2::Status::fail(
            "attrdata preview not applied: apply or clear before "
            "saving (a session in progress is never saved as a "
            "final state; the attrdata profile itself persists)");
    if (paldataCaptured_ && paldataHasPreview_ &&
        paldataState().changedCount > 0)
        return playback2::Status::fail(
            "paldata preview not applied: apply or clear before "
            "saving (a session in progress is never saved as a "
            "final state; the paldata profile itself persists)");
    if (macrodataCaptured_ && macrodataHasPreview_ &&
        macrodataState().changedCount > 0)
        return playback2::Status::fail(
            "macrodata preview not applied: apply or clear before "
            "saving (a session in progress is never saved as a "
            "final state; profile and live library persist, "
            "macros are never executed)");
    if (teachdataCaptured_ && teachdataHasPreview_ &&
        teachdataState().changedCount > 0)
        return playback2::Status::fail(
            "teachdata preview not applied: apply or clear "
            "before saving (a session in progress is never "
            "saved as a final state; profile and live library "
            "persist, no intent/inference is executed)");
    if (userdataCaptured_ && userdataHasPreview_ &&
        userdataState().changedCount > 0)
        return playback2::Status::fail(
            "userdata preview not applied: apply or clear "
            "before saving (a session in progress is never "
            "saved as a final state; profile and live library "
            "persist, no login/auth is performed)");
    if (tcdataCaptured_ && tcdataHasPreview_ &&
        tcdataState().changedCount > 0)
        return playback2::Status::fail(
            "tcdata preview not applied: apply or clear before "
            "saving (a session in progress is never saved as a "
            "final state; profile and live catalog persist, no "
            "cue is fired)");
    if (beatdataCaptured_ && beatdataHasPreview_ &&
        beatdataState().changedCount > 0)
        return playback2::Status::fail(
            "beatdata preview not applied: apply or clear "
            "before saving (a session in progress is never "
            "saved as a final state; profile and live catalog "
            "persist, no audio is analysed or played)");
    if (cmddataCaptured_ && cmddataHasPreview_ &&
        cmddataState().changedCount > 0)
        return playback2::Status::fail(
            "cmddata preview not applied: apply or clear "
            "before saving (a session in progress is never "
            "saved as a final state; profile and live library "
            "persist, no line is executed)");
    project_.executorState = executorStateSerialize();
    const core::ProjectResult result = project_.save(path);
    if (!result.ok) return playback2::Status::fail(result.error);
    return playback2::Status::success();
}

playback2::Status ShowEngine::loadShowFile(const std::string& path) {
    if (path.empty())
        return playback2::Status::fail("empty show path");
    core::Project project;
    const core::ProjectResult result = project.load(path);
    if (!result.ok) return playback2::Status::fail(result.error);
    loadProject(std::move(project));  // restores executor state if present
    if (!executorRestoreError_.empty())
        return playback2::Status::fail("show loaded, executor state not "
                                       "restored: " +
                                       executorRestoreError_);
    return playback2::Status::success();
}

void ShowEngine::rebuild() {
    const int prevCueNumber = currentCueNumber();
    const std::size_t prevSlotCount = slots_.size();

    fixtureInfos_.clear();
    universeIds_.clear();
    slots_.clear();
    fixtureIndexById_.clear();
    attributeIds_.clear();
    attributeNames_.clear();
    slotByFixtureAttr_.clear();

    const auto fixtures = project_.patch.fixtures();
    fixtureInfos_.reserve(fixtures.size());
    for (const auto& f : fixtures) {
        const core::FixtureProfile* profile = project_.patch.profile(f.profileId);
        const core::FixtureMode* mode = profile ? profile->findMode(f.modeName) : nullptr;
        if (!mode) continue;  // patch manager guarantees validity; stay safe
        FixtureInfo info;
        info.id = f.id; info.name = f.name; info.profileId = f.profileId;
        info.modeName = f.modeName; info.universe = f.universe; info.address = f.address;
        info.footprint = mode->footprint();
        info.hasDimmer = mode->findAttribute("DIMMER") != nullptr;
        info.hasColor = mode->findAttribute("RED") != nullptr;
        info.hasPanTilt = mode->findAttribute("PAN") != nullptr &&
                          mode->findAttribute("TILT") != nullptr;
        const int fixtureIdx = static_cast<int>(fixtureInfos_.size());
        fixtureIndexById_[f.id] = fixtureIdx;
        fixtureInfos_.push_back(info);
        if (std::find(universeIds_.begin(), universeIds_.end(), f.universe) == universeIds_.end())
            universeIds_.push_back(f.universe);
        if (!stagePositions_.count(f.id)) {
            const double n = static_cast<double>(std::max<std::size_t>(fixtures.size(), 1));
            stagePositions_[f.id] = {-6.0 + 12.0 * fixtureIdx / n, 0.0, 4.0, 0.0};
        }
        int offset = 0;
        for (const auto& ch : mode->channels) {
            Slot slot;
            slot.fixtureIndex = fixtureIdx;
            slot.channelOffset = f.address - 1 + offset;
            slot.bits = ch.bits;
            slot.defaultValue = clamp01(ch.defaultValue);
            slot.isDimmer = ch.attribute == "DIMMER";
            const bool isColor = ch.attribute == "RED" || ch.attribute == "GREEN" ||
                                 ch.attribute == "BLUE" || ch.attribute == "WHITE";
            slot.gmScaled = slot.isDimmer || (!info.hasDimmer && isColor);
            if (slot.isDimmer) slot.directorRole = DirectorRole::Dimmer;
            else if (ch.attribute == "RED") slot.directorRole = DirectorRole::Red;
            else if (ch.attribute == "GREEN") slot.directorRole = DirectorRole::Green;
            else if (ch.attribute == "BLUE") slot.directorRole = DirectorRole::Blue;
            else if (ch.attribute == "WHITE") slot.directorRole = DirectorRole::White;
            else if (ch.attribute == "PAN") slot.directorRole = DirectorRole::Pan;
            else if (ch.attribute == "TILT") slot.directorRole = DirectorRole::Tilt;
            else if (ch.attribute == "STROBE") slot.directorRole = DirectorRole::Strobe;
            else if (ch.attribute == "SHUTTER") slot.directorRole = DirectorRole::Shutter;
            auto [ait, inserted] = attributeIds_.try_emplace(
                ch.attribute, static_cast<int>(attributeIds_.size()));
            if (inserted) attributeNames_.push_back(ch.attribute);
            slot.attributeId = ait->second;
            const std::int64_t key = (static_cast<std::int64_t>(f.id) << 32) |
                                     static_cast<std::uint32_t>(ait->second);
            slotByFixtureAttr_[key] = static_cast<int>(slots_.size());
            slots_.push_back(slot);
            offset += ch.byteWidth();
        }
    }
    std::sort(universeIds_.begin(), universeIds_.end());
    for (auto& slot : slots_) {
        const int universe = fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)].universe;
        slot.universeIndex = static_cast<int>(
            std::lower_bound(universeIds_.begin(), universeIds_.end(), universe) -
            universeIds_.begin());
    }

    // Programmer flat layer, re-resolved from the source model.
    programmerValues_.assign(slots_.size(), 0.0);
    programmerPresent_.assign(slots_.size(), 0);
    for (const auto& [fid, attrs] : project_.console.programmer.values())
        for (const auto& [attr, v] : attrs) {
            const int s = slotIndex(fid, attr);
            if (s >= 0) {
                programmerValues_[static_cast<std::size_t>(s)] = clamp01(v);
                programmerPresent_[static_cast<std::size_t>(s)] = 1;
            }
        }

    // Park flat layer, re-resolved from the identity registry. Entries
    // whose fixture is unpatched stay registered but inactive.
    parkValues_.assign(slots_.size(), 0.0);
    parkPresent_.assign(slots_.size(), 0);
    for (auto& [key, entry] : parkEntries_) {
        const int s = slotIndex(entry.fixtureId, entry.attribute);
        entry.active = s >= 0;
        if (s >= 0) {
            parkValues_[static_cast<std::size_t>(s)] = clamp01(entry.value);
            parkPresent_[static_cast<std::size_t>(s)] = 1;
        }
    }

    // Highlight flat resolution, re-derived from the identity state.
    // Selection entries unpatched / without DIMMER stay inactive.
    highlightValues_.assign(slots_.size(), 0.0);
    highlightPresent_.assign(slots_.size(), 0);
    highlightRole_.assign(slots_.size(), 0);
    resolveHighlightRoles();

    // Fx-snapshot flat layer, re-resolved from the identity registry.
    // Entries whose fixture is unpatched stay registered but inactive.
    fxSnapshotValues_.assign(slots_.size(), 0.0);
    fxSnapshotPresent_.assign(slots_.size(), 0);
    for (auto& [key, entry] : fxSnapshotEntries_) {
        const int s = slotIndex(entry.fixtureId, entry.attribute);
        entry.active = s >= 0;
        if (s >= 0) {
            fxSnapshotValues_[static_cast<std::size_t>(s)] =
                clamp01(entry.value);
            fxSnapshotPresent_[static_cast<std::size_t>(s)] = 1;
        }
    }

    // Sneak flat layer, re-resolved from the identity record: a
    // running transition survives rebuild/move; unpatched entries
    // stay registered but inactive. belowProgrammerValues_ is
    // refreshed by renderFrame() below.
    belowProgrammerValues_.assign(slots_.size(), 0.0);
    resolveSneakFlat();
    // Blind session identity record survives rebuild/move; entries
    // whose fixture is unpatched stay registered but inactive.
    refreshBlindFlat();
    // Align/fan identity rows survive rebuild/move; unpatched rows
    // stay registered but inactive (counted).
    refreshAlignFanFlat();
    // Home/clone identity rows likewise.
    refreshHomeFlat();
    refreshCloneFlat();
    refreshProgdataFlat();
    refreshAttrdataFlat();
    refreshPaldataFlat();

    // Cue targets: tracking (or cue-only) resolved once, here, not per frame.
    cueMetas_.clear(); cueTargetValues_.clear(); cueTargetPresent_.clear();
    if (const core::Sequence* seq = activeSequence()) {
        std::vector<double> tracked(slots_.size(), 0.0);
        std::vector<char> trackedPresent(slots_.size(), 0);
        for (const auto& cue : seq->cues()) {
            if (!seq->tracking) {
                std::fill(tracked.begin(), tracked.end(), 0.0);
                std::fill(trackedPresent.begin(), trackedPresent.end(), 0);
            }
            for (const auto& [fid, attrs] : cue.values)
                for (const auto& [attr, v] : attrs) {
                    const int s = slotIndex(fid, attr);
                    if (s >= 0) {
                        tracked[static_cast<std::size_t>(s)] = clamp01(v);
                        trackedPresent[static_cast<std::size_t>(s)] = 1;
                    }
                }
            cueMetas_.push_back({cue.number, cue.fadeIn, cue.fadeOut, cue.delay,
                                 cue.follow, cue.followTime});
            cueTargetValues_.push_back(tracked);
            cueTargetPresent_.push_back(trackedPresent);
        }
    }
    currentCueIndex_ = -1;
    for (std::size_t i = 0; i < cueMetas_.size(); ++i)
        if (cueMetas_[i].number == prevCueNumber) currentCueIndex_ = static_cast<int>(i);
    if (cueFromValues_.size() != slots_.size() || prevSlotCount != slots_.size()) {
        cueFromValues_.assign(slots_.size(), 0.0);
        cueFromPresent_.assign(slots_.size(), 0);
    }

    // Effects flat mapping; later effects overwrite earlier on the same slot
    // (same rule as core::EffectEngine::valuesAt).
    flatEffects_.clear();
    for (auto& slot : slots_) slot.effectIndex = -1;
    // EffectEngine exposes no iteration; probe ids via stored instances is
    // impossible, so ShowEngine tracks effects through addEffect/removeEffect
    // by rebuilding from a shadow list kept in sync there. See effectShadow_.
    rebuildEffectsFromShadow();

    directorScratch_.assign(fixtureInfos_.size(), DirectorFixtureScratch{});
    for (auto& slot : frameSlots_) {
        slot.assign(universeIds_.size(), UniverseFrame{});
        for (std::size_t i = 0; i < universeIds_.size(); ++i) slot[i].universe = universeIds_[i];
    }
    liveValues_.assign(slots_.size(), 0.0);
    effectiveValues_.assign(slots_.size(), 0.0);
    syncExecutorLayer();
    nextFrameSlot_ = 0;
    renderFrame();
    // Structure changed: patch/cue/programmer/effect models must refresh.
    bump(ChangeDomain::Patch);
    bump(ChangeDomain::CueList);
    bump(ChangeDomain::Programmer);
    bump(ChangeDomain::Effects);
    bump(ChangeDomain::Playback);
    bump(ChangeDomain::Park);
    bump(ChangeDomain::Highlight);
    bump(ChangeDomain::FxSnapshot);
    bump(ChangeDomain::Sneak);
    bump(ChangeDomain::Blind);
    bump(ChangeDomain::AlignFan);
    bump(ChangeDomain::Home);
    bump(ChangeDomain::Clone);
    bump(ChangeDomain::Progdata);
    bump(ChangeDomain::Attrdata);
}

int ShowEngine::fixtureIndex(int fixtureId) const {
    auto it = fixtureIndexById_.find(fixtureId);
    return it == fixtureIndexById_.end() ? -1 : it->second;
}
int ShowEngine::slotIndex(int fixtureId, const std::string& attribute) const {
    auto ait = attributeIds_.find(upper(attribute));
    if (ait == attributeIds_.end()) return -1;
    const std::int64_t key = (static_cast<std::int64_t>(fixtureId) << 32) |
                             static_cast<std::uint32_t>(ait->second);
    auto it = slotByFixtureAttr_.find(key);
    return it == slotByFixtureAttr_.end() ? -1 : it->second;
}

// ---------------------------------------------------------------- structure
core::PatchResult ShowEngine::patchFixture(core::FixtureInstance fixture) {
    auto r = project_.patch.patch(std::move(fixture));
    if (r.ok) rebuild();
    return r;
}
core::PatchResult ShowEngine::unpatchFixture(int fixtureId) {
    auto r = project_.patch.unpatch(fixtureId);
    if (r.ok) { stagePositions_.erase(fixtureId); rebuild(); }
    return r;
}
core::PatchResult ShowEngine::moveFixture(int fixtureId, int universe, int address) {
    auto r = project_.patch.move(fixtureId, universe, address);
    if (r.ok) rebuild();
    return r;
}
std::vector<FixtureInfo> ShowEngine::fixtures() const { return fixtureInfos_; }

// ---------------------------------------------------------------- programmer
bool ShowEngine::setProgrammerAttribute(int fixtureId, const std::string& attribute, double v01) {
    const int s = slotIndex(fixtureId, attribute);
    if (s < 0) return false;
    const bool changed = !programmerPresent_[static_cast<std::size_t>(s)] ||
        programmerValues_[static_cast<std::size_t>(s)] != clamp01(v01);
    project_.console.programmer.setAttribute(fixtureId, attribute, v01);
    programmerValues_[static_cast<std::size_t>(s)] = clamp01(v01);
    programmerPresent_[static_cast<std::size_t>(s)] = 1;
    if (changed) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        noteProgrammerChangedSessions();
    }
    return true;
}
bool ShowEngine::releaseProgrammerAttribute(int fixtureId, const std::string& attribute) {
    const int s = slotIndex(fixtureId, attribute);
    if (s < 0) return false;
    const bool changed = programmerPresent_[static_cast<std::size_t>(s)] != 0;
    project_.console.programmer.releaseAttribute(fixtureId, attribute);
    programmerPresent_[static_cast<std::size_t>(s)] = 0;
    if (changed) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        noteProgrammerChangedSessions();
    }
    return true;
}
void ShowEngine::clearProgrammer() {
    const bool changed = std::any_of(programmerPresent_.begin(),
        programmerPresent_.end(), [](char c) { return c != 0; }) ||
        !project_.console.programmer.values().empty();
    project_.console.programmer.clearValues();
    std::fill(programmerPresent_.begin(), programmerPresent_.end(), 0);
    if (changed) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        noteProgrammerChangedSessions();
    }
}
std::optional<double> ShowEngine::programmerValue(int fixtureId,
                                                  const std::string& attribute) const {
    return project_.console.programmer.value(fixtureId, attribute);
}

// ---------------------------------------------------------------- park
bool ShowEngine::parkAttribute(int fixtureId, const std::string& attribute,
                               double v01, const std::string& source) {
    const int s = slotIndex(fixtureId, attribute);
    if (s < 0 || !std::isfinite(v01)) return false;
    const std::string src = source.empty() ? "manual" : source;
    if (src != "manual" && src != "current" && src != "import") return false;
    ParkEntry entry;
    entry.fixtureId = fixtureId;
    entry.attribute = upper(attribute);
    entry.value = clamp01(v01);
    entry.source = src;
    entry.active = true;
    const auto key = std::make_pair(fixtureId, entry.attribute);
    const auto it = parkEntries_.find(key);
    const bool changed = it == parkEntries_.end() ||
        it->second.value != entry.value || it->second.source != entry.source;
    parkEntries_[key] = entry;
    parkValues_[static_cast<std::size_t>(s)] = entry.value;
    parkPresent_[static_cast<std::size_t>(s)] = 1;
    if (changed) bump(ChangeDomain::Park);
    return true;
}
bool ShowEngine::unparkAttribute(int fixtureId, const std::string& attribute) {
    const auto it = parkEntries_.find({fixtureId, upper(attribute)});
    if (it == parkEntries_.end()) return false;
    parkEntries_.erase(it);
    const int s = slotIndex(fixtureId, attribute);
    if (s >= 0) parkPresent_[static_cast<std::size_t>(s)] = 0;
    bump(ChangeDomain::Park);
    return true;
}
int ShowEngine::unparkFixture(int fixtureId) {
    int removed = 0;
    for (auto it = parkEntries_.begin(); it != parkEntries_.end();) {
        if (it->first.first == fixtureId) {
            const int s = slotIndex(fixtureId, it->second.attribute);
            if (s >= 0) parkPresent_[static_cast<std::size_t>(s)] = 0;
            it = parkEntries_.erase(it);
            ++removed;
        } else ++it;
    }
    if (removed) bump(ChangeDomain::Park);
    return removed;
}
void ShowEngine::clearPark() {
    if (parkEntries_.empty()) return;
    parkEntries_.clear();
    std::fill(parkPresent_.begin(), parkPresent_.end(), 0);
    bump(ChangeDomain::Park);
}
std::optional<double> ShowEngine::parkValue(int fixtureId,
                                            const std::string& attribute) const {
    const auto it = parkEntries_.find({fixtureId, upper(attribute)});
    if (it == parkEntries_.end()) return std::nullopt;
    return it->second.value;
}
std::size_t ShowEngine::parkActiveCount() const {
    std::size_t n = 0;
    for (const auto& [key, entry] : parkEntries_) if (entry.active) ++n;
    return n;
}
std::vector<ParkEntry> ShowEngine::parkEntries() const {
    std::vector<ParkEntry> out;
    out.reserve(parkEntries_.size());
    for (const auto& [key, entry] : parkEntries_) out.push_back(entry);
    return out;  // map order: fixture id, then attribute
}
std::string ShowEngine::parkStateJson() const {
    std::string out = "{\"parked\":" + std::to_string(parkEntries_.size());
    out += ",\"active\":" + std::to_string(parkActiveCount());
    out += ",\"inactive\":" +
           std::to_string(parkEntries_.size() - parkActiveCount());
    out += ",\"priority\":50,\"entries\":[";
    bool first = true;
    for (const auto& [key, e] : parkEntries_) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"value\":" + num(e.value);
        out += ",\"source\":\"" + jsonEscape(e.source) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false") + "}";
    }
    out += "]}";
    return out;
}

// ---------------------------------------------------------------- highlight
void ShowEngine::resolveHighlightRoles() {
    highlightFocusByFixture_.assign(fixtureInfos_.size(), 0);
    if (highlightMode_ == HighlightMode::Off) return;
    auto mark = [&](int fixtureId) {
        const int idx = fixtureIndex(fixtureId);
        if (idx >= 0)
            highlightFocusByFixture_[static_cast<std::size_t>(idx)] = 1;
    };
    if (highlightStep_ >= 0 &&
        highlightStep_ < static_cast<int>(highlightSelection_.size()))
        mark(highlightSelection_[static_cast<std::size_t>(highlightStep_)]);
    else if (highlightStep_ < 0)
        for (int id : highlightSelection_) mark(id);
}
bool ShowEngine::setHighlight(const std::string& mode,
                              const std::vector<int>& selection, int step,
                              double level, double othersFactor) {
    HighlightMode m;
    if (mode == "off") m = HighlightMode::Off;
    else if (mode == "highlight") m = HighlightMode::Highlight;
    else if (mode == "solo") m = HighlightMode::Solo;
    else return false;
    const auto levelOk = [](double v) {
        return std::isfinite(v) && v >= 0.0 && v <= 1.0;
    };
    if (!levelOk(level) || !levelOk(othersFactor)) return false;
    if (selection.size() > 512) return false;
    if (m != HighlightMode::Off && selection.empty()) return false;
    if (step < -1 || step >= static_cast<int>(selection.size())) return false;
    for (std::size_t i = 0; i < selection.size(); ++i) {
        if (selection[i] <= 0) return false;
        for (std::size_t j = i + 1; j < selection.size(); ++j)
            if (selection[j] == selection[i]) return false;
    }
    if (m == highlightMode_ && selection == highlightSelection_ &&
        step == highlightStep_ && level == highlightLevel_ &&
        othersFactor == highlightOthers_)
        return true;  // identical state: no-op, no version bump
    highlightMode_ = m;
    highlightSelection_ = selection;
    highlightStep_ = step;
    highlightLevel_ = level;
    highlightOthers_ = othersFactor;
    resolveHighlightRoles();
    bump(ChangeDomain::Highlight);
    return true;
}
void ShowEngine::clearHighlight() {
    if (highlightMode_ == HighlightMode::Off && highlightSelection_.empty() &&
        highlightStep_ == -1)
        return;
    highlightMode_ = HighlightMode::Off;
    highlightSelection_.clear();
    highlightStep_ = -1;
    highlightLevel_ = 1.0;
    highlightOthers_ = 0.15;
    resolveHighlightRoles();
    bump(ChangeDomain::Highlight);
}
HighlightState ShowEngine::highlightState() const {
    HighlightState st;
    st.mode = highlightMode_ == HighlightMode::Highlight ? "highlight"
            : highlightMode_ == HighlightMode::Solo ? "solo" : "off";
    st.selection = highlightSelection_;
    st.step = highlightStep_;
    st.level = highlightLevel_;
    st.othersFactor = highlightOthers_;
    if (highlightActive())
        for (std::size_t i = 0; i < fixtureInfos_.size(); ++i) {
            if (!fixtureInfos_[i].hasDimmer) continue;
            if (i < highlightFocusByFixture_.size() &&
                highlightFocusByFixture_[i])
                ++st.focusActive;
            else
                ++st.dimmedActive;
        }
    for (int id : highlightSelection_) {
        const int idx = fixtureIndex(id);
        if (idx < 0 ||
            !fixtureInfos_[static_cast<std::size_t>(idx)].hasDimmer)
            ++st.inactive;
    }
    return st;
}
std::string ShowEngine::highlightStateJson() const {
    const HighlightState st = highlightState();
    std::string out = "{\"mode\":\"" + st.mode + "\",\"priority\":45";
    out += ",\"selection\":[";
    for (std::size_t i = 0; i < st.selection.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.selection[i]);
    out += "],\"step\":" + std::to_string(st.step);
    out += ",\"focused\":" +
           std::to_string(st.step >= 0 &&
                                  st.step < static_cast<int>(st.selection.size())
                              ? st.selection[static_cast<std::size_t>(st.step)]
                              : 0);
    out += ",\"level\":" + num(st.level);
    out += ",\"others\":" + num(st.othersFactor);
    out += ",\"focusActive\":" + std::to_string(st.focusActive);
    out += ",\"dimmedActive\":" + std::to_string(st.dimmedActive);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"persisted\":false}";
    return out;
}

// ---------------------------------------------------------------- fx snapshot
bool ShowEngine::adoptFxSnapshot(const std::vector<FxSnapshotEntry>& entries,
                                 const std::string& source, double phase) {
    const std::string src = source.empty() ? "fx2" : source;
    if (src != "fx2" && src != "manual" && src != "import") return false;
    if (!std::isfinite(phase)) return false;
    if (entries.empty() || entries.size() > 8192) return false;
    // Validate everything before touching state (atomic adopt/update):
    // a stale patch row refuses the whole snapshot, never a partial one.
    std::map<std::pair<int, std::string>, FxSnapshotEntry> next;
    for (FxSnapshotEntry e : entries) {
        if (e.fixtureId <= 0 || e.attribute.empty()) return false;
        if (!std::isfinite(e.value) || e.value < 0.0 || e.value > 1.0)
            return false;
        e.attribute = upper(e.attribute);
        for (char c : e.attribute)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' &&
                c != '-' && c != '.')
                return false;
        if (slotIndex(e.fixtureId, e.attribute) < 0) return false;
        e.active = true;
        if (!next.emplace(std::make_pair(e.fixtureId, e.attribute), e)
                 .second)
            return false;  // duplicate identity
    }
    bool identical = src == fxSnapshotSource_ && phase == fxSnapshotPhase_ &&
                     next.size() == fxSnapshotEntries_.size();
    if (identical)
        for (const auto& [key, e] : next) {
            const auto it = fxSnapshotEntries_.find(key);
            if (it == fxSnapshotEntries_.end() ||
                it->second.value != e.value) {
                identical = false;
                break;
            }
        }
    if (identical) return true;  // no-op success, no version bump
    fxSnapshotEntries_ = std::move(next);
    fxSnapshotSource_ = src;
    fxSnapshotPhase_ = phase;
    std::fill(fxSnapshotPresent_.begin(), fxSnapshotPresent_.end(), 0);
    for (const auto& [key, e] : fxSnapshotEntries_) {
        const int s = slotIndex(e.fixtureId, e.attribute);
        if (s >= 0) {
            fxSnapshotValues_[static_cast<std::size_t>(s)] = e.value;
            fxSnapshotPresent_[static_cast<std::size_t>(s)] = 1;
        }
    }
    bump(ChangeDomain::FxSnapshot);
    return true;
}
void ShowEngine::clearFxSnapshot() {
    if (fxSnapshotEntries_.empty()) return;
    fxSnapshotEntries_.clear();
    fxSnapshotSource_.clear();
    fxSnapshotPhase_ = 0.0;
    std::fill(fxSnapshotPresent_.begin(), fxSnapshotPresent_.end(), 0);
    bump(ChangeDomain::FxSnapshot);
}
std::optional<double> ShowEngine::fxSnapshotValue(
    int fixtureId, const std::string& attribute) const {
    const auto it = fxSnapshotEntries_.find({fixtureId, upper(attribute)});
    if (it == fxSnapshotEntries_.end()) return std::nullopt;
    return it->second.value;
}
std::size_t ShowEngine::fxSnapshotActiveCount() const {
    std::size_t n = 0;
    for (const auto& [key, entry] : fxSnapshotEntries_)
        if (entry.active) ++n;
    return n;
}
FxSnapshotState ShowEngine::fxSnapshotState() const {
    FxSnapshotState st;
    st.entries.reserve(fxSnapshotEntries_.size());
    for (const auto& [key, e] : fxSnapshotEntries_) st.entries.push_back(e);
    st.source = fxSnapshotSource_;
    st.phase = fxSnapshotPhase_;
    st.activeCount = fxSnapshotActiveCount();
    st.inactive = st.entries.size() - st.activeCount;
    return st;
}
std::string ShowEngine::fxSnapshotStateJson() const {
    const FxSnapshotState st = fxSnapshotState();
    std::string out = "{\"adopted\":" +
        std::string(st.entries.empty() ? "false" : "true");
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"priority\":35,\"source\":\"" + jsonEscape(st.source) + "\"";
    out += ",\"phase\":" + num(st.phase);
    out += ",\"persisted\":true,\"entries\":[";
    bool first = true;
    for (const FxSnapshotEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"value\":" + num(e.value);
        out += ",\"active\":" +
               std::string(e.active ? "true" : "false") + "}";
    }
    out += "]}";
    return out;
}

// ---------------------------------------------------------------- sneak
double ShowEngine::sneakElapsed() const {
    const double total = sneakTargets_.empty()
        ? sneakDuration_
        : sneakDuration_ +
              sneakStagger_ * static_cast<double>(sneakTargets_.size() - 1);
    if (sneakPhase_ == SneakPhase::Running)
        return std::clamp(time_ - sneakStartTime_, 0.0, total);
    if (sneakPhase_ == SneakPhase::Completed) return total;
    if (sneakPhase_ == SneakPhase::Cancelled)
        return std::clamp(sneakFrozenElapsed_, 0.0, total);
    return 0.0;
}
double ShowEngine::sneakSample(const SneakEntry& e, double elapsed) const {
    const double local = sneakDuration_ <= 0.0
        ? (elapsed >= e.delay ? 1.0 : 0.0)
        : (elapsed - e.delay) / sneakDuration_;
    return clamp01(e.from + (e.base - e.from) *
                                sneakCurveAt(sneakCurve_, local));
}
void ShowEngine::resolveSneakFlat() {
    sneakFromValues_.assign(slots_.size(), 0.0);
    sneakBaseValues_.assign(slots_.size(), 0.0);
    sneakDelays_.assign(slots_.size(), 0.0);
    sneakPresent_.assign(slots_.size(), 0);
    for (SneakEntry& e : sneakEntries_) {
        const int slot = slotIndex(e.fixtureId, e.attribute);
        e.active = slot >= 0;
        if (slot >= 0 && sneakPhase_ == SneakPhase::Running) {
            const std::size_t si = static_cast<std::size_t>(slot);
            sneakFromValues_[si] = e.from;
            sneakBaseValues_[si] = e.base;
            sneakDelays_[si] = e.delay;
            sneakPresent_[si] = 1;
        }
    }
}
namespace {
// Capture validation shared by preview/start. Returns entries or
// nullopt (atomic refusal). Caller renders first so
// belowProgrammerValues_ is the merge at the current virtual instant.
std::optional<std::vector<SneakEntry>> captureSneakEntries(
    const ShowEngine& engine, const std::vector<int>& targets,
    const std::string& scope, const std::string& curve, double duration,
    double stagger, const std::vector<double>& belowProgrammer,
    const std::vector<double>& programmerValues,
    const std::vector<char>& programmerPresent,
    const std::vector<FixtureInfo>& fixtures,
    const std::vector<std::string>& attributeNames,
    const std::function<int(int, const std::string&)>& slotOf,
    const std::function<int(int)>& fixtureOf) {
    (void)engine;
    if (!sneakValidScope(scope) || !sneakValidCurve(curve))
        return std::nullopt;
    if (!std::isfinite(duration) || duration < 0.0 || duration > 60.0 ||
        !std::isfinite(stagger) || stagger < 0.0 || stagger > 5.0)
        return std::nullopt;
    if (targets.empty() || targets.size() > 512) return std::nullopt;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (targets[i] <= 0 || fixtureOf(targets[i]) < 0)
            return std::nullopt;  // stale selection: refuse, never guess
        for (std::size_t j = i + 1; j < targets.size(); ++j)
            if (targets[j] == targets[i]) return std::nullopt;
    }
    std::vector<SneakEntry> entries;
    for (std::size_t ti = 0; ti < targets.size(); ++ti) {
        const int fid = targets[ti];
        (void)fixtures;
        for (const std::string& attr : attributeNames) {
            if (!sneakInScope(scope, attr)) continue;
            const int slot = slotOf(fid, attr);
            if (slot < 0) continue;
            const std::size_t si = static_cast<std::size_t>(slot);
            if (si >= programmerPresent.size() || !programmerPresent[si])
                continue;  // sneak releases programmer values only
            SneakEntry e;
            e.fixtureId = fid;
            e.attribute = attr;
            e.from = clamp01(programmerValues[si]);
            e.base = si < belowProgrammer.size()
                         ? clamp01(belowProgrammer[si]) : 0.0;
            e.delay = stagger * static_cast<double>(ti);
            e.changed = std::abs(e.from - e.base) > 1e-9;
            e.active = true;
            entries.push_back(e);
            if (entries.size() > 8192) return std::nullopt;
        }
    }
    if (entries.empty()) return std::nullopt;  // nothing to release
    return entries;
}
}  // namespace
std::optional<SneakState> ShowEngine::previewSneak(
    const std::vector<int>& targets, const std::string& scope,
    const std::string& curve, double duration, double stagger) {
    renderFrame();  // base = merge at this virtual instant, not stale
    auto entries = captureSneakEntries(
        *this, targets, scope, curve, duration, stagger,
        belowProgrammerValues_, programmerValues_, programmerPresent_,
        fixtureInfos_, attributeNames_,
        [this](int f, const std::string& a) { return slotIndex(f, a); },
        [this](int f) { return fixtureIndex(f); });
    if (!entries) return std::nullopt;
    SneakState st;
    st.phase = "preview";
    st.targets = targets;
    st.scope = scope;
    st.curve = curve;
    st.duration = duration;
    st.stagger = stagger;
    st.total = duration + stagger * static_cast<double>(targets.size() - 1);
    st.entries = *entries;
    st.activeCount = st.entries.size();
    for (const SneakEntry& e : st.entries)
        (e.changed ? st.changedCount : st.alreadyCount)++;
    st.canUndo = !sneakUndo_.empty();
    st.canRedo = !sneakRedo_.empty();
    return st;
}
void ShowEngine::pushSneakUndo(
    const std::vector<std::pair<int, std::string>>& affected) {
    SneakSnapshot snap;
    snap.phase = sneakPhase_;
    snap.targets = sneakTargets_;
    snap.scope = sneakScope_;
    snap.curve = sneakCurve_;
    snap.duration = sneakDuration_;
    snap.stagger = sneakStagger_;
    snap.elapsed = sneakElapsed();
    snap.entries = sneakEntries_;
    for (const auto& key : affected)
        snap.programmer.push_back(
            {key, programmerValue(key.first, key.second)});
    sneakUndo_.push_back(std::move(snap));
    if (sneakUndo_.size() > 32) sneakUndo_.erase(sneakUndo_.begin());
    sneakRedo_.clear();
}
void ShowEngine::setProgrammerIdentity(int fixtureId,
                                       const std::string& attribute,
                                       std::optional<double> value) {
    if (value)
        project_.console.programmer.setAttribute(fixtureId, attribute,
                                                 *value);
    else
        project_.console.programmer.releaseAttribute(fixtureId, attribute);
    const int slot = slotIndex(fixtureId, attribute);
    if (slot >= 0) {
        const std::size_t si = static_cast<std::size_t>(slot);
        programmerPresent_[si] = value ? 1 : 0;
        if (value) programmerValues_[si] = clamp01(*value);
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    noteProgrammerChangedSessions();
}
void ShowEngine::restoreSneakSnapshot(const SneakSnapshot& snap) {
    for (const auto& [key, value] : snap.programmer)
        setProgrammerIdentity(key.first, key.second, value);
    sneakPhase_ = snap.phase;
    sneakTargets_ = snap.targets;
    sneakScope_ = snap.scope;
    sneakCurve_ = snap.curve;
    sneakDuration_ = snap.duration;
    sneakStagger_ = snap.stagger;
    sneakEntries_ = snap.entries;
    sneakFrozenElapsed_ = snap.elapsed;
    sneakStartTime_ = time_ - snap.elapsed;  // rebase on virtual clock
    resolveSneakFlat();
    bump(ChangeDomain::Sneak);
}
bool ShowEngine::startSneak(const std::vector<int>& targets,
                            const std::string& scope,
                            const std::string& curve, double duration,
                            double stagger) {
    if (sneakRunning()) return false;  // cancel/complete first
    renderFrame();  // capture base from the current merge, never stale
    auto entries = captureSneakEntries(
        *this, targets, scope, curve, duration, stagger,
        belowProgrammerValues_, programmerValues_, programmerPresent_,
        fixtureInfos_, attributeNames_,
        [this](int f, const std::string& a) { return slotIndex(f, a); },
        [this](int f) { return fixtureIndex(f); });
    if (!entries) return false;
    std::vector<std::pair<int, std::string>> affected;
    affected.reserve(entries->size());
    for (const SneakEntry& e : *entries)
        affected.push_back({e.fixtureId, e.attribute});
    pushSneakUndo(affected);
    sneakTargets_ = targets;
    sneakScope_ = scope;
    sneakCurve_ = curve;
    sneakDuration_ = duration;
    sneakStagger_ = stagger;
    sneakEntries_ = std::move(*entries);
    sneakStartTime_ = time_;
    sneakFrozenElapsed_ = 0.0;
    const double total =
        duration + stagger * static_cast<double>(targets.size() - 1);
    sneakPhase_ = total <= 0.0 ? SneakPhase::Completed
                               : SneakPhase::Running;
    // Release the captured programmer values: the pri-38 layer holds
    // the fade, a fresh programmer tweak (pri 40) wins instantly.
    for (const auto& key : affected)
        releaseProgrammerAttribute(key.first, key.second);
    resolveSneakFlat();
    bump(ChangeDomain::Sneak);
    return true;
}
bool ShowEngine::cancelSneak() {
    if (!sneakRunning()) return false;
    const double elapsed = sneakElapsed();
    std::vector<std::pair<int, std::string>> affected;
    for (const SneakEntry& e : sneakEntries_)
        affected.push_back({e.fixtureId, e.attribute});
    pushSneakUndo(affected);
    // Freeze the current sample into the programmer (no jump);
    // attributes re-tweaked during the fade keep the operator value.
    for (const SneakEntry& e : sneakEntries_)
        if (!programmerValue(e.fixtureId, e.attribute))
            setProgrammerIdentity(e.fixtureId, e.attribute,
                                  sneakSample(e, elapsed));
    sneakPhase_ = SneakPhase::Cancelled;
    sneakFrozenElapsed_ = elapsed;
    resolveSneakFlat();
    bump(ChangeDomain::Sneak);
    return true;
}
bool ShowEngine::completeSneak() {
    if (!sneakRunning()) return false;
    std::vector<std::pair<int, std::string>> affected;
    for (const SneakEntry& e : sneakEntries_)
        affected.push_back({e.fixtureId, e.attribute});
    pushSneakUndo(affected);
    sneakPhase_ = SneakPhase::Completed;
    sneakFrozenElapsed_ = sneakElapsed();
    resolveSneakFlat();  // layer off: live underlying revealed
    bump(ChangeDomain::Sneak);
    return true;
}
bool ShowEngine::sneakUndo() {
    if (sneakUndo_.empty()) return false;
    SneakSnapshot snap = sneakUndo_.back();
    sneakUndo_.pop_back();
    // Current state (same affected identities) becomes the redo point.
    std::vector<std::pair<int, std::string>> affected;
    for (const auto& [key, value] : snap.programmer) affected.push_back(key);
    SneakSnapshot current;
    current.phase = sneakPhase_;
    current.targets = sneakTargets_;
    current.scope = sneakScope_;
    current.curve = sneakCurve_;
    current.duration = sneakDuration_;
    current.stagger = sneakStagger_;
    current.elapsed = sneakElapsed();
    current.entries = sneakEntries_;
    for (const auto& key : affected)
        current.programmer.push_back(
            {key, programmerValue(key.first, key.second)});
    sneakRedo_.push_back(std::move(current));
    if (sneakRedo_.size() > 32) sneakRedo_.erase(sneakRedo_.begin());
    restoreSneakSnapshot(snap);
    return true;
}
bool ShowEngine::sneakRedo() {
    if (sneakRedo_.empty()) return false;
    SneakSnapshot snap = sneakRedo_.back();
    sneakRedo_.pop_back();
    std::vector<std::pair<int, std::string>> affected;
    for (const auto& [key, value] : snap.programmer) affected.push_back(key);
    SneakSnapshot current;
    current.phase = sneakPhase_;
    current.targets = sneakTargets_;
    current.scope = sneakScope_;
    current.curve = sneakCurve_;
    current.duration = sneakDuration_;
    current.stagger = sneakStagger_;
    current.elapsed = sneakElapsed();
    current.entries = sneakEntries_;
    for (const auto& key : affected)
        current.programmer.push_back(
            {key, programmerValue(key.first, key.second)});
    sneakUndo_.push_back(std::move(current));
    if (sneakUndo_.size() > 32) sneakUndo_.erase(sneakUndo_.begin());
    restoreSneakSnapshot(snap);
    return true;
}
SneakState ShowEngine::sneakState() const {
    SneakState st;
    st.phase = sneakPhase_ == SneakPhase::Running ? "running"
               : sneakPhase_ == SneakPhase::Completed ? "completed"
               : sneakPhase_ == SneakPhase::Cancelled ? "cancelled"
                                                      : "idle";
    st.targets = sneakTargets_;
    st.scope = sneakScope_;
    st.curve = sneakCurve_;
    st.duration = sneakDuration_;
    st.stagger = sneakStagger_;
    st.total = sneakTargets_.empty()
        ? sneakDuration_
        : sneakDuration_ + sneakStagger_ * static_cast<double>(
                                               sneakTargets_.size() - 1);
    st.elapsed = sneakElapsed();
    st.progress = st.total > 0.0 ? clamp01(st.elapsed / st.total)
                  : (sneakPhase_ == SneakPhase::Completed ? 1.0 : 0.0);
    st.entries = sneakEntries_;
    for (const SneakEntry& e : st.entries) {
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (e.changed) ++st.changedCount; else ++st.alreadyCount;
    }
    st.canUndo = !sneakUndo_.empty();
    st.canRedo = !sneakRedo_.empty();
    return st;
}
namespace {
std::string sneakJson(const SneakState& st,
                      const std::function<double(const SneakEntry&)>& sample) {
    std::string out = "{\"phase\":\"" + st.phase + "\",\"priority\":38";
    out += ",\"running\":" +
           std::string(st.phase == "running" ? "true" : "false");
    out += ",\"targets\":[";
    for (std::size_t i = 0; i < st.targets.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.targets[i]);
    out += "],\"scope\":\"" + jsonEscape(st.scope) + "\"";
    out += ",\"curve\":\"" + jsonEscape(st.curve) + "\"";
    out += ",\"duration\":" + num(st.duration);
    out += ",\"stagger\":" + num(st.stagger);
    out += ",\"total\":" + num(st.total);
    out += ",\"elapsed\":" + num(st.elapsed);
    out += ",\"progress\":" + num(st.progress);
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"persisted\":false,\"entries\":[";
    bool first = true;
    for (const SneakEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"from\":" + num(e.from);
        out += ",\"base\":" + num(e.base);
        out += ",\"value\":" + num(sample(e));
        out += ",\"delay\":" + num(e.delay);
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"active\":" + std::string(e.active ? "true" : "false") +
               "}";
    }
    out += "]}";
    return out;
}
}  // namespace
std::string ShowEngine::sneakStateJson() const {
    const SneakState st = sneakState();
    return sneakJson(st, [this, &st](const SneakEntry& e) {
        return sneakSample(e, st.elapsed);
    });
}
std::optional<std::string> ShowEngine::sneakPreviewJson(
    const std::vector<int>& targets, const std::string& scope,
    const std::string& curve, double duration, double stagger) {
    auto preview = previewSneak(targets, scope, curve, duration, stagger);
    if (!preview) return std::nullopt;
    return sneakJson(*preview,
                     [](const SneakEntry& e) { return e.from; });
}
std::optional<double> ShowEngine::sneakValue(
    int fixtureId, const std::string& attribute) const {
    const std::string attr = upper(attribute);
    for (const SneakEntry& e : sneakEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr)
            return sneakSample(e, sneakElapsed());
    return std::nullopt;
}


// ---------------------------------------------------------------- blind
namespace {
// Presence is significant: absent != 0. Values compare with the same
// epsilon the sneak changed-flag uses.
bool blindSameState(bool aPresent, double aValue, bool bPresent,
                    double bValue) {
    if (aPresent != bPresent) return false;
    return !aPresent || std::abs(aValue - bValue) <= 1e-9;
}
bool blindValidAttribute(const std::string& attr) {
    if (attr.empty() || attr.size() > 31) return false;
    for (char c : attr)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' &&
            c != '-' && c != '.')
            return false;
    return true;
}
}  // namespace
BlindEntry ShowEngine::blindEntryComputed(const BlindEntry& stored) const {
    BlindEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.liveMoved = !blindSameState(e.livePresent, e.liveValue,
                                  e.basePresent, e.baseValue);
    e.blindMoved = !blindSameState(e.blindPresent, e.blindValue,
                                   e.basePresent, e.baseValue);
    e.diff = !blindSameState(e.blindPresent, e.blindValue,
                             e.livePresent, e.liveValue);
    e.kind = !e.diff ? ""
             : (e.blindPresent && !e.livePresent) ? "added"
             : (!e.blindPresent && e.livePresent) ? "removed"
                                                  : "changed";
    e.conflict = false;
    e.resolution.clear();
    if (e.diff) {
        if (blindStrategy_ == "keep-live") e.resolution = "live";
        else if (blindStrategy_ == "keep-blind") e.resolution = "blind";
        else {
            const auto it =
                blindResolutions_.find({e.fixtureId, e.attribute});
            if (it != blindResolutions_.end()) e.resolution = it->second;
            else if (e.blindMoved && !e.liveMoved) e.resolution = "blind";
            else if (e.liveMoved && !e.blindMoved) e.resolution = "live";
            else e.conflict = true;  // both moved, differently
        }
    }
    const bool takeBlind = e.diff && e.resolution == "blind";
    e.mergedPresent = takeBlind ? e.blindPresent : e.livePresent;
    e.mergedValue = takeBlind ? e.blindValue : e.liveValue;
    return e;
}
void ShowEngine::refreshBlindFlat() {
    blindFlatPresent_.assign(slots_.size(), 0);
    blindFlatValuePresent_.assign(slots_.size(), 0);
    blindFlatValues_.assign(slots_.size(), 0.0);
    blindFlatBasePresent_.assign(slots_.size(), 0);
    blindFlatBaseValues_.assign(slots_.size(), 0.0);
    blindFlatConflict_.assign(slots_.size(), 0);
    blindFlatMergedPresent_.assign(slots_.size(), 0);
    blindFlatMergedValues_.assign(slots_.size(), 0.0);
    if (!blindCaptured_) return;
    for (auto& [key, stored] : blindEntries_) {
        const BlindEntry e = blindEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;  // inactive: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        blindFlatPresent_[si] = 1;
        blindFlatValuePresent_[si] = e.blindPresent ? 1 : 0;
        blindFlatValues_[si] = e.blindValue;
        blindFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        blindFlatBaseValues_[si] = e.baseValue;
        blindFlatConflict_[si] = e.conflict ? 1 : 0;
        blindFlatMergedPresent_[si] = e.mergedPresent ? 1 : 0;
        blindFlatMergedValues_[si] = e.mergedValue;
    }
}
void ShowEngine::pushBlindUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    BlindSnapshot snap;
    snap.captured = blindCaptured_;
    snap.strategy = blindStrategy_;
    snap.entries = blindEntries_;
    snap.resolutions = blindResolutions_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    blindUndo_.push_back(std::move(snap));
    if (blindUndo_.size() > 32) blindUndo_.erase(blindUndo_.begin());
    blindRedo_.clear();
}
void ShowEngine::restoreBlindSnapshot(const BlindSnapshot& snap) {
    // Programmer writes go through the identity model directly (no
    // per-entry blind refresh); flat tables refresh once at the end.
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        noteProgrammerChangedSessions();
    }
    blindCaptured_ = snap.captured;
    blindStrategy_ = snap.strategy;
    blindEntries_ = snap.entries;
    blindResolutions_ = snap.resolutions;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
}
bool ShowEngine::blindCapture() {
    renderFrame();  // baseMerge = merge at this virtual instant
    pushBlindUndo();
    blindEntries_.clear();
    blindResolutions_.clear();
    for (const auto& [fid, attrs] : project_.console.programmer.values())
        for (const auto& [attr, v] : attrs) {
            BlindEntry e;
            e.fixtureId = fid;
            e.attribute = upper(attr);
            e.basePresent = true;
            e.baseValue = clamp01(v);
            e.blindPresent = true;
            e.blindValue = e.baseValue;
            const int slot = slotIndex(fid, e.attribute);
            e.active = slot >= 0;
            if (slot >= 0) {
                const std::size_t si = static_cast<std::size_t>(slot);
                // Merged pri <= 40 context: programmer wins, then a
                // running sneak sample, then the pri <= 35 merge.
                e.baseMerge = programmerPresent_[si]
                    ? programmerValues_[si]
                    : (si < sneakPresent_.size() && sneakPresent_[si])
                        ? clamp01(sneakFromValues_[si] +
                                  (sneakBaseValues_[si] -
                                   sneakFromValues_[si]) *
                                      sneakCurveAt(
                                          sneakCurve_,
                                          sneakDuration_ <= 0.0
                                              ? ((time_ - sneakStartTime_) >=
                                                         sneakDelays_[si]
                                                     ? 1.0 : 0.0)
                                              : ((time_ - sneakStartTime_) -
                                                 sneakDelays_[si]) /
                                                    sneakDuration_))
                        : belowProgrammerValues_[si];
            } else {
                e.baseMerge = e.baseValue;  // unpatched: programmer only
            }
            blindEntries_[{fid, e.attribute}] = e;
        }
    blindCaptured_ = true;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindSet(int fixtureId, const std::string& attribute,
                          double v01) {
    if (!blindCaptured_ || fixtureId <= 0) return false;
    if (!std::isfinite(v01) || v01 < 0.0 || v01 > 1.0) return false;
    const std::string attr = upper(attribute);
    if (!blindValidAttribute(attr)) return false;
    const auto key = std::make_pair(fixtureId, attr);
    const auto it = blindEntries_.find(key);
    if (it == blindEntries_.end()) {
        // New identities must be real patched slots (never invented);
        // existing inactive entries stay editable while unpatched.
        if (slotIndex(fixtureId, attr) < 0) return false;
        if (blindEntries_.size() >= 8192) return false;
        pushBlindUndo();
        BlindEntry e;
        e.fixtureId = fixtureId;
        e.attribute = attr;
        e.active = true;
        const int slot = slotIndex(fixtureId, attr);
        const std::size_t si = static_cast<std::size_t>(slot);
        e.baseMerge = programmerPresent_[si] ? programmerValues_[si]
                                             : belowProgrammerValues_[si];
        e.blindPresent = true;
        e.blindValue = v01;
        blindEntries_[key] = e;
    } else {
        if (it->second.blindPresent &&
            std::abs(it->second.blindValue - v01) <= 1e-9)
            return true;  // identical: no-op, no undo, no bump
        pushBlindUndo();
        it->second.blindPresent = true;
        it->second.blindValue = v01;
    }
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindRemove(int fixtureId, const std::string& attribute) {
    if (!blindCaptured_) return false;
    const auto it = blindEntries_.find({fixtureId, upper(attribute)});
    if (it == blindEntries_.end()) return false;
    if (!it->second.blindPresent) return true;  // already absent: no-op
    pushBlindUndo();
    it->second.blindPresent = false;
    it->second.blindValue = 0.0;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindReset() {
    if (!blindCaptured_) return false;
    bool changed = !blindResolutions_.empty();
    for (const auto& [key, e] : blindEntries_)
        if (!blindSameState(e.blindPresent, e.blindValue, e.basePresent,
                            e.baseValue))
            changed = true;
    if (!changed) return true;
    pushBlindUndo();
    for (auto& [key, e] : blindEntries_) {
        e.blindPresent = e.basePresent;
        e.blindValue = e.baseValue;
    }
    blindResolutions_.clear();
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindSetStrategy(const std::string& strategy) {
    if (!blindCaptured_) return false;
    if (strategy != "per-attribute" && strategy != "keep-live" &&
        strategy != "keep-blind")
        return false;
    if (strategy == blindStrategy_) return true;  // no-op
    pushBlindUndo();
    blindStrategy_ = strategy;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindResolve(int fixtureId, const std::string& attribute,
                              const std::string& side) {
    if (!blindCaptured_ || (side != "live" && side != "blind"))
        return false;
    const auto key = std::make_pair(fixtureId, upper(attribute));
    const auto it = blindEntries_.find(key);
    if (it == blindEntries_.end()) return false;
    if (!blindEntryComputed(it->second).diff) return false;
    const auto rit = blindResolutions_.find(key);
    if (rit != blindResolutions_.end() && rit->second == side)
        return true;  // identical: no-op
    pushBlindUndo();
    blindResolutions_[key] = side;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
int ShowEngine::blindResolveAll(const std::string& side) {
    if (!blindCaptured_ || (side != "live" && side != "blind")) return -1;
    std::vector<std::pair<int, std::string>> diffs;
    for (const auto& [key, e] : blindEntries_)
        if (blindEntryComputed(e).diff) diffs.push_back(key);
    if (diffs.empty()) return 0;
    pushBlindUndo();
    for (const auto& key : diffs) blindResolutions_[key] = side;
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return static_cast<int>(diffs.size());
}
bool ShowEngine::blindApply() {
    if (!blindCaptured_) return false;
    // Recompute against the live programmer at apply time: a preview
    // can never commit stale. Unresolved conflicts refuse atomically
    // (programmer and session untouched).
    const BlindState st = blindState();
    if (st.conflictCount > 0) return false;
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const BlindEntry& e : st.entries)
        if (!blindSameState(e.mergedPresent, e.mergedValue, e.livePresent,
                            e.liveValue)) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute},
                             e.mergedPresent
                                 ? std::optional<double>(e.mergedValue)
                                 : std::nullopt});
        }
    bool rebaseChanges = !blindResolutions_.empty();
    for (const BlindEntry& e : st.entries)
        if (!blindSameState(e.basePresent, e.baseValue, e.mergedPresent,
                            e.mergedValue) ||
            !blindSameState(e.blindPresent, e.blindValue, e.mergedPresent,
                            e.mergedValue))
            rebaseChanges = true;
    if (affected.empty() && !rebaseChanges) return true;  // clean no-op
    pushBlindUndo(affected, guard);
    // Atomic write into the programmer (pri 40), session identities
    // only; identities outside the session are never touched.
    for (const BlindEntry& e : st.entries) {
        if (blindSameState(e.mergedPresent, e.mergedValue, e.livePresent,
                           e.liveValue))
            continue;
        if (e.mergedPresent)
            project_.console.programmer.setAttribute(e.fixtureId,
                                                     e.attribute,
                                                     e.mergedValue);
        else
            project_.console.programmer.releaseAttribute(e.fixtureId,
                                                         e.attribute);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = e.mergedPresent ? 1 : 0;
            if (e.mergedPresent) programmerValues_[si] = e.mergedValue;
        }
    }
    if (!affected.empty()) {
        bump(ChangeDomain::Programmer);
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        noteProgrammerChangedSessions();
    }
    // Rebase: base = blind = merged = live for every session identity.
    for (const BlindEntry& e : st.entries) {
        BlindEntry& stored = blindEntries_[{e.fixtureId, e.attribute}];
        stored.basePresent = e.mergedPresent;
        stored.baseValue = e.mergedValue;
        stored.blindPresent = e.mergedPresent;
        stored.blindValue = e.mergedValue;
    }
    blindResolutions_.clear();
    renderFrame();
    for (auto& [key, stored] : blindEntries_) {
        const int slot = slotIndex(stored.fixtureId, stored.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            stored.baseMerge = programmerPresent_[si]
                ? programmerValues_[si] : belowProgrammerValues_[si];
        } else {
            stored.baseMerge = stored.baseValue;
        }
    }
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindDiscard() {
    if (!blindCaptured_) return false;
    pushBlindUndo();
    blindCaptured_ = false;
    blindEntries_.clear();
    blindResolutions_.clear();
    refreshBlindFlat();
    bump(ChangeDomain::Blind);
    return true;
}
bool ShowEngine::blindUndo() {
    if (blindUndo_.empty()) return false;
    BlindSnapshot snap = blindUndo_.back();
    // Guarded apply-undo: refuse rather than clobber a live edit
    // made after the apply.
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!blindSameState(current.has_value(), current.value_or(0.0),
                            expected.has_value(), expected.value_or(0.0)))
            return false;
    }
    blindUndo_.pop_back();
    BlindSnapshot current;
    current.captured = blindCaptured_;
    current.strategy = blindStrategy_;
    current.entries = blindEntries_;
    current.resolutions = blindResolutions_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    blindRedo_.push_back(std::move(current));
    if (blindRedo_.size() > 32) blindRedo_.erase(blindRedo_.begin());
    restoreBlindSnapshot(snap);
    return true;
}
bool ShowEngine::blindRedo() {
    if (blindRedo_.empty()) return false;
    BlindSnapshot snap = blindRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!blindSameState(current.has_value(), current.value_or(0.0),
                            expected.has_value(), expected.value_or(0.0)))
            return false;
    }
    blindRedo_.pop_back();
    BlindSnapshot current;
    current.captured = blindCaptured_;
    current.strategy = blindStrategy_;
    current.entries = blindEntries_;
    current.resolutions = blindResolutions_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    blindUndo_.push_back(std::move(current));
    if (blindUndo_.size() > 32) blindUndo_.erase(blindUndo_.begin());
    restoreBlindSnapshot(snap);
    return true;
}
BlindState ShowEngine::blindState() const {
    BlindState st;
    st.captured = blindCaptured_;
    st.strategy = blindStrategy_;
    st.canUndo = !blindUndo_.empty();
    st.canRedo = !blindRedo_.empty();
    if (!blindCaptured_) return st;
    st.entries.reserve(blindEntries_.size());
    for (const auto& [key, stored] : blindEntries_) {
        BlindEntry e = blindEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (e.livePresent) ++st.liveCount;
        if (e.blindPresent) ++st.blindCount;
        if (e.diff) ++st.diffCount;
        if (e.conflict) ++st.conflictCount;
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.conflictCount == 0;
    return st;
}
namespace {
std::string blindEntryJson(const BlindEntry& e) {
    auto optNum = [](bool present, double v) {
        return present ? num(v) : std::string("null");
    };
    std::string out = "{\"fixture\":" + std::to_string(e.fixtureId);
    out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
    out += ",\"base\":" + optNum(e.basePresent, e.baseValue);
    out += ",\"merge\":" + num(e.baseMerge);
    out += ",\"live\":" + optNum(e.livePresent, e.liveValue);
    out += ",\"blind\":" + optNum(e.blindPresent, e.blindValue);
    out += ",\"merged\":" + optNum(e.mergedPresent, e.mergedValue);
    out += ",\"kind\":\"" + e.kind + "\"";
    out += ",\"diff\":" + std::string(e.diff ? "true" : "false");
    out += ",\"conflict\":" + std::string(e.conflict ? "true" : "false");
    out += ",\"resolution\":\"" + e.resolution + "\"";
    out += ",\"liveMoved\":" + std::string(e.liveMoved ? "true" : "false");
    out += ",\"blindMoved\":" +
           std::string(e.blindMoved ? "true" : "false");
    out += ",\"active\":" + std::string(e.active ? "true" : "false") + "}";
    return out;
}
}  // namespace
std::string ShowEngine::blindStateJson() const {
    const BlindState st = blindState();
    std::string out = "{\"captured\":" +
        std::string(st.captured ? "true" : "false");
    out += ",\"strategy\":\"" + st.strategy + "\",\"priority\":40";
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"liveCount\":" + std::to_string(st.liveCount);
    out += ",\"blindCount\":" + std::to_string(st.blindCount);
    out += ",\"diffCount\":" + std::to_string(st.diffCount);
    out += ",\"conflicts\":" + std::to_string(st.conflictCount);
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"persisted\":false,\"entries\":[";
    bool first = true;
    for (const BlindEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += blindEntryJson(e);
    }
    out += "],\"diff\":[";
    first = true;
    for (const BlindEntry& e : st.entries) {
        if (!e.diff) continue;
        if (!first) out += ",";
        first = false;
        out += blindEntryJson(e);
    }
    out += "],\"merged\":[";
    first = true;
    for (const BlindEntry& e : st.entries) {
        if (!e.mergedPresent) continue;
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"value\":" + num(e.mergedValue) + "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::blindValue(
    int fixtureId, const std::string& attribute) const {
    if (!blindCaptured_) return std::nullopt;
    const auto it = blindEntries_.find({fixtureId, upper(attribute)});
    if (it == blindEntries_.end() || !it->second.blindPresent)
        return std::nullopt;
    return it->second.blindValue;
}


// ---------------------------------------------------------------- align/fan
namespace {
bool alignFanSameState(bool aPresent, double aValue, bool bPresent,
                       double bValue) {
    if (aPresent != bPresent) return false;
    return !aPresent || std::abs(aValue - bValue) <= 1e-9;
}
}  // namespace
AlignFanEntry ShowEngine::alignFanEntryComputed(
    const AlignFanEntry& stored) const {
    AlignFanEntry e = stored;
    e.active = slotIndex(e.fixtureId, alignFanAttribute_) >= 0;
    const auto live = programmerValue(e.fixtureId, alignFanAttribute_);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.changed = e.previewPresent &&
        !alignFanSameState(true, e.previewValue, e.basePresent,
                           e.baseValue);
    e.stale = (e.previewPresent || e.phasePresent) &&
        !alignFanSameState(e.livePresent, e.liveValue, e.basePresent,
                           e.baseValue);
    return e;
}
void ShowEngine::refreshAlignFanFlat() {
    alignFanFlatPresent_.assign(slots_.size(), 0);
    alignFanFlatBasePresent_.assign(slots_.size(), 0);
    alignFanFlatBaseValues_.assign(slots_.size(), 0.0);
    alignFanFlatPreviewPresent_.assign(slots_.size(), 0);
    alignFanFlatPreviewValues_.assign(slots_.size(), 0.0);
    alignFanFlatChanged_.assign(slots_.size(), 0);
    alignFanFlatClamped_.assign(slots_.size(), 0);
    alignFanFlatStale_.assign(slots_.size(), 0);
    alignFanFlatPhasePresent_.assign(slots_.size(), 0);
    alignFanFlatPhaseValues_.assign(slots_.size(), 0.0);
    alignFanFlatIndex_.assign(slots_.size(), -1);
    if (!alignFanCaptured_) return;
    for (auto& stored : alignFanEntries_) {
        const AlignFanEntry e = alignFanEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, alignFanAttribute_);
        if (slot < 0) continue;  // inactive: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        alignFanFlatPresent_[si] = 1;
        alignFanFlatIndex_[si] = e.index;
        alignFanFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        alignFanFlatBaseValues_[si] = e.baseValue;
        alignFanFlatPreviewPresent_[si] = e.previewPresent ? 1 : 0;
        alignFanFlatPreviewValues_[si] = e.previewValue;
        alignFanFlatChanged_[si] = e.changed ? 1 : 0;
        alignFanFlatClamped_[si] = e.clamped ? 1 : 0;
        alignFanFlatStale_[si] = e.stale ? 1 : 0;
        alignFanFlatPhasePresent_[si] = e.phasePresent ? 1 : 0;
        alignFanFlatPhaseValues_[si] = e.phaseDeg;
    }
}
void ShowEngine::pushAlignFanUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    AlignFanSnapshot snap;
    snap.captured = alignFanCaptured_;
    snap.attribute = alignFanAttribute_;
    snap.op = alignFanOp_;
    snap.opA = alignFanOpA_; snap.opB = alignFanOpB_;
    snap.opSeed = alignFanOpSeed_;
    snap.entries = alignFanEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    alignFanUndo_.push_back(std::move(snap));
    if (alignFanUndo_.size() > 32) alignFanUndo_.erase(alignFanUndo_.begin());
    alignFanRedo_.clear();
}
void ShowEngine::restoreAlignFanSnapshot(const AlignFanSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        noteProgrammerChangedSessions();
    }
    alignFanCaptured_ = snap.captured;
    alignFanAttribute_ = snap.attribute;
    alignFanOp_ = snap.op;
    alignFanOpA_ = snap.opA; alignFanOpB_ = snap.opB;
    alignFanOpSeed_ = snap.opSeed;
    alignFanEntries_ = snap.entries;
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
}
bool ShowEngine::alignFanCapture(
    const std::string& attribute,
    const std::vector<AlignFanCaptureRow>& rows) {
    const std::string attr = upper(attribute);
    if (!blindValidAttribute(attr)) return false;
    if (rows.empty() || rows.size() > 512) return false;
    std::vector<AlignFanEntry> entries;
    entries.reserve(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const AlignFanCaptureRow& r = rows[i];
        if (r.fixtureId <= 0) return false;
        if (r.hasGrid &&
            !(std::isfinite(r.gridX) && r.gridX >= 0.0 && r.gridX <= 1.0 &&
              std::isfinite(r.gridY) && r.gridY >= 0.0 && r.gridY <= 1.0))
            return false;
        for (const AlignFanEntry& seen : entries)
            if (seen.fixtureId == r.fixtureId) return false;
        // Identity must be a real patched slot at capture (never
        // invented); later unpatch makes the row inactive, counted.
        if (slotIndex(r.fixtureId, attr) < 0) return false;
        AlignFanEntry e;
        e.fixtureId = r.fixtureId;
        e.index = static_cast<int>(i);
        e.hasGrid = r.hasGrid;
        e.gridX = r.hasGrid ? r.gridX : 0.0;
        e.gridY = r.hasGrid ? r.gridY : 0.0;
        const auto live = programmerValue(r.fixtureId, attr);
        e.basePresent = live.has_value();
        e.baseValue = live.value_or(0.0);
        e.active = true;
        entries.push_back(e);
    }
    pushAlignFanUndo();
    alignFanCaptured_ = true;
    alignFanAttribute_ = attr;
    alignFanOp_.clear();
    alignFanOpA_ = alignFanOpB_ = 0.0;
    alignFanOpSeed_ = 0;
    alignFanEntries_ = std::move(entries);
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
    return true;
}
bool ShowEngine::alignFanOp(const std::string& op, double a, double b,
                            std::uint32_t seed) {
    if (!alignFanCaptured_ || alignFanEntries_.empty()) return false;
    progtools::Op coreOp;
    if (!progtools::opFromName(op, coreOp)) return false;
    // Preview core: progtools::Session fed with the LIVE programmer
    // (base refreshed at op time), ordered identity + grid coords.
    // Any core refusal (missing values, missing grid, bad params)
    // leaves the previous preview/session untouched.
    progtools::Session session;
    std::string err;
    if (!session.beginCapture(alignFanAttribute_, err)) return false;
    std::vector<std::optional<double>> live;
    live.reserve(alignFanEntries_.size());
    for (const AlignFanEntry& e : alignFanEntries_) {
        const auto v = programmerValue(e.fixtureId, alignFanAttribute_);
        live.push_back(v);
        const bool ok = e.hasGrid
            ? session.addFixtureGrid(std::to_string(e.fixtureId),
                                     v.has_value(), v.value_or(0.0),
                                     e.gridX, e.gridY, err)
            : session.addFixture(std::to_string(e.fixtureId),
                                 v.has_value(), v.value_or(0.0), err);
        if (!ok) return false;
    }
    if (!session.finishCapture(err)) return false;
    if (!session.applyOp(coreOp, a, b, seed, err)) return false;
    pushAlignFanUndo();
    const std::vector<progtools::Row>& rows = session.rows();
    for (std::size_t i = 0; i < alignFanEntries_.size(); ++i) {
        AlignFanEntry& e = alignFanEntries_[i];
        e.basePresent = live[i].has_value();
        e.baseValue = live[i].value_or(0.0);
        e.previewPresent = rows[i].hasPreview;
        e.previewValue = rows[i].preview;
        e.clamped = rows[i].clamped;
        e.phasePresent = rows[i].hasPhase;
        e.phaseDeg = rows[i].phaseDeg;
    }
    alignFanOp_ = op;
    alignFanOpA_ = a; alignFanOpB_ = b; alignFanOpSeed_ = seed;
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
    return true;
}
bool ShowEngine::alignFanClearPreview() {
    if (!alignFanCaptured_) return false;
    bool any = false;
    for (const AlignFanEntry& e : alignFanEntries_)
        if (e.previewPresent || e.phasePresent) any = true;
    if (!any) return false;
    pushAlignFanUndo();
    for (AlignFanEntry& e : alignFanEntries_) {
        e.previewPresent = false; e.previewValue = 0.0;
        e.clamped = false;
        e.phasePresent = false; e.phaseDeg = 0.0;
    }
    alignFanOp_.clear();
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
    return true;
}
bool ShowEngine::alignFanApply() {
    if (!alignFanCaptured_) return false;
    const AlignFanState st = alignFanState();
    // Phase is not an attribute: never applied to the programmer.
    if (!st.hasPreview || st.hasPhase) return false;
    // Stale guard on EVERY row: a live tweak since the preview
    // (changed or no-op row) refuses the whole apply atomically.
    if (st.staleCount > 0) return false;
    if (st.changedCount == 0) return true;  // clean no-op
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const AlignFanEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, alignFanAttribute_});
            guard.push_back({{e.fixtureId, alignFanAttribute_},
                             e.previewValue});
        }
    pushAlignFanUndo(affected, guard);
    // Transactional write (validated above; identity model writes
    // cannot fail): programmer pri 40, fixed changed set only,
    // unpatched rows write identity (re-patch reactivates).
    for (const AlignFanEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId,
                                                 alignFanAttribute_,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, alignFanAttribute_);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    noteProgrammerChangedSessions();
    // Rebase: base = applied live for every row; preview kept with
    // changed == 0 (second apply is a clean no-op).
    for (AlignFanEntry& e : alignFanEntries_) {
        const auto v = programmerValue(e.fixtureId, alignFanAttribute_);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
    }
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
    return true;
}
bool ShowEngine::alignFanDiscard() {
    if (!alignFanCaptured_) return false;
    pushAlignFanUndo();
    alignFanCaptured_ = false;
    alignFanAttribute_.clear(); alignFanOp_.clear();
    alignFanEntries_.clear();
    refreshAlignFanFlat();
    bump(ChangeDomain::AlignFan);
    return true;
}
bool ShowEngine::alignFanUndo() {
    if (alignFanUndo_.empty()) return false;
    AlignFanSnapshot snap = alignFanUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;  // history unchanged, no clobber
    }
    alignFanUndo_.pop_back();
    AlignFanSnapshot current;
    current.captured = alignFanCaptured_;
    current.attribute = alignFanAttribute_;
    current.op = alignFanOp_;
    current.opA = alignFanOpA_; current.opB = alignFanOpB_;
    current.opSeed = alignFanOpSeed_;
    current.entries = alignFanEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    alignFanRedo_.push_back(std::move(current));
    if (alignFanRedo_.size() > 32) alignFanRedo_.erase(alignFanRedo_.begin());
    restoreAlignFanSnapshot(snap);
    return true;
}
bool ShowEngine::alignFanRedo() {
    if (alignFanRedo_.empty()) return false;
    AlignFanSnapshot snap = alignFanRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    alignFanRedo_.pop_back();
    AlignFanSnapshot current;
    current.captured = alignFanCaptured_;
    current.attribute = alignFanAttribute_;
    current.op = alignFanOp_;
    current.opA = alignFanOpA_; current.opB = alignFanOpB_;
    current.opSeed = alignFanOpSeed_;
    current.entries = alignFanEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    alignFanUndo_.push_back(std::move(current));
    if (alignFanUndo_.size() > 32) alignFanUndo_.erase(alignFanUndo_.begin());
    restoreAlignFanSnapshot(snap);
    return true;
}
AlignFanState ShowEngine::alignFanState() const {
    AlignFanState st;
    st.captured = alignFanCaptured_;
    st.attribute = alignFanAttribute_;
    st.op = alignFanOp_;
    st.opA = alignFanOpA_; st.opB = alignFanOpB_;
    st.opSeed = alignFanOpSeed_;
    st.canUndo = !alignFanUndo_.empty();
    st.canRedo = !alignFanRedo_.empty();
    if (!alignFanCaptured_) return st;
    st.entries.reserve(alignFanEntries_.size());
    for (const AlignFanEntry& stored : alignFanEntries_) {
        AlignFanEntry e = alignFanEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (!e.livePresent) ++st.missingCount;
        if (e.hasGrid) ++st.gridCount;
        if (e.previewPresent) st.hasPreview = true;
        if (e.phasePresent) st.hasPhase = true;
        if (e.changed) ++st.changedCount;
        if (e.previewPresent && e.clamped) ++st.clampedCount;
        if (e.stale) ++st.staleCount;
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && !st.hasPhase && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::alignFanStateJson() const {
    const AlignFanState st = alignFanState();
    auto optNum = [](bool present, double v) {
        return present ? num(v) : std::string("null");
    };
    std::string out = "{\"captured\":" +
        std::string(st.captured ? "true" : "false");
    out += ",\"attribute\":\"" + jsonEscape(st.attribute) + "\"";
    out += ",\"op\":\"" + jsonEscape(st.op) + "\",\"priority\":40";
    out += ",\"opA\":" + num(st.opA) + ",\"opB\":" + num(st.opB);
    out += ",\"opSeed\":" + std::to_string(st.opSeed);
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"missing\":" + std::to_string(st.missingCount);
    out += ",\"gridCount\":" + std::to_string(st.gridCount);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"clamped\":" + std::to_string(st.clampedCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"hasPreview\":" + std::string(st.hasPreview ? "true" : "false");
    out += ",\"hasPhase\":" + std::string(st.hasPhase ? "true" : "false");
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"persisted\":false,\"rows\":[";
    bool first = true;
    for (const AlignFanEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"current\":" + optNum(e.livePresent, e.liveValue);
        out += ",\"base\":" + optNum(e.basePresent, e.baseValue);
        out += ",\"preview\":" + optNum(e.previewPresent, e.previewValue);
        out += ",\"changed\":" + std::string(e.changed ? "true" : "false");
        out += ",\"clamped\":" + std::string(e.clamped ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"x\":" + optNum(e.hasGrid, e.gridX);
        out += ",\"y\":" + optNum(e.hasGrid, e.gridY);
        out += ",\"phase\":" + optNum(e.phasePresent, e.phaseDeg);
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::alignFanPreviewValue(
    int fixtureId) const {
    if (!alignFanCaptured_) return std::nullopt;
    for (const AlignFanEntry& e : alignFanEntries_)
        if (e.fixtureId == fixtureId)
            return e.previewPresent
                ? std::optional<double>(e.previewValue) : std::nullopt;
    return std::nullopt;
}


// ---------------------------------------------------------------- home
namespace {
bool homeCloneValidScope(const std::string& scope) {
    return scope == "all" || scope == "dimmer" || scope == "position" ||
           scope == "color" || scope == "beam";
}
bool homeValidDefaultAttribute(const std::string& attr) {
    if (attr.empty() || attr.size() > 64) return false;
    for (char c : attr) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_';
        if (!ok) return false;
    }
    return true;
}
bool homeCloneValidSelection(const std::vector<int>& ids) {
    if (ids.empty() || ids.size() > 512) return false;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] <= 0) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (ids[j] == ids[i]) return false;
    }
    return true;
}
int homeRoleCode(const std::string& role) {
    if (role == "home") return 1;
    if (role == "already") return 2;
    if (role == "missing-live") return 3;
    if (role == "no-home") return 4;
    return 0;
}
int cloneRoleCode(const std::string& role) {
    if (role == "clone") return 1;
    if (role == "already") return 2;
    if (role == "missing-target") return 3;
    if (role == "no-source") return 4;
    if (role == "self") return 5;
    return 0;
}
}  // namespace

void ShowEngine::noteProgrammerChangedSessions() {
    if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
    if (cloneCaptured_) { refreshCloneFlat(); bump(ChangeDomain::Clone); }
    if (progdataCaptured_) {
        refreshProgdataFlat();
        bump(ChangeDomain::Progdata);
    }
    if (attrdataCaptured_) {
        refreshAttrdataFlat();
        bump(ChangeDomain::Attrdata);
    }
    if (paldataCaptured_) {
        refreshPaldataFlat(); bump(ChangeDomain::Paldata);
    }
}

HomeEntry ShowEngine::homeEntryComputed(const HomeEntry& stored) const {
    HomeEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.changed = homeHasPreview_ && e.previewPresent &&
        !alignFanSameState(true, e.previewValue, e.basePresent,
                           e.baseValue);
    e.stale = homeHasPreview_ &&
        !alignFanSameState(e.livePresent, e.liveValue, e.basePresent,
                           e.baseValue);
    return e;
}
void ShowEngine::refreshHomeFlat() {
    homeFlatPresent_.assign(slots_.size(), 0);
    homeFlatBasePresent_.assign(slots_.size(), 0);
    homeFlatBaseValues_.assign(slots_.size(), 0.0);
    homeFlatPreviewPresent_.assign(slots_.size(), 0);
    homeFlatPreviewValues_.assign(slots_.size(), 0.0);
    homeFlatChanged_.assign(slots_.size(), 0);
    homeFlatStale_.assign(slots_.size(), 0);
    homeFlatIndex_.assign(slots_.size(), -1);
    homeFlatRole_.assign(slots_.size(), 0);
    if (!homeCaptured_) return;
    for (auto& stored : homeEntries_) {
        const HomeEntry e = homeEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;  // inactive: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        homeFlatPresent_[si] = 1;
        homeFlatIndex_[si] = e.index;
        homeFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        homeFlatBaseValues_[si] = e.baseValue;
        homeFlatPreviewPresent_[si] =
            (homeHasPreview_ && e.previewPresent) ? 1 : 0;
        homeFlatPreviewValues_[si] = e.previewValue;
        homeFlatChanged_[si] = e.changed ? 1 : 0;
        homeFlatStale_[si] = e.stale ? 1 : 0;
        homeFlatRole_[si] = homeHasPreview_ ? homeRoleCode(e.role) : 0;
    }
}
bool ShowEngine::buildHomeEntries(const std::vector<int>& selection,
                                  const std::string& scope,
                                  std::vector<HomeEntry>& out) const {
    std::vector<HomeEntry> entries;
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const int fid = selection[i];
        std::vector<std::string> attrs;
        for (const Slot& slot : slots_) {
            if (fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)]
                    .id != fid)
                continue;
            const std::string& attr =
                attributeNames_[static_cast<std::size_t>(slot.attributeId)];
            if (std::find(attrs.begin(), attrs.end(), attr) == attrs.end())
                attrs.push_back(attr);
        }
        // Recompute keeps identities captured earlier even while the
        // fixture is unpatched (inactive rows survive preview).
        if (homeCaptured_ && selection == homeSelection_)
            for (const HomeEntry& old : homeEntries_)
                if (old.fixtureId == fid &&
                    std::find(attrs.begin(), attrs.end(), old.attribute) ==
                        attrs.end())
                    attrs.push_back(old.attribute);
        for (const std::string& attr : attrs) {
            if (!home::Engine::inScope(scope, attr)) continue;
            HomeEntry e;
            e.fixtureId = fid;
            e.index = static_cast<int>(i);
            e.attribute = attr;
            const auto live = programmerValue(fid, attr);
            e.basePresent = live.has_value();
            e.baseValue = live.value_or(0.0);
            const auto def = homeDefaults_.find(attr);
            e.previewPresent = def != homeDefaults_.end();
            e.previewValue = e.previewPresent ? def->second : 0.0;
            if (!e.previewPresent) e.role = "no-home";
            else if (!e.basePresent) e.role = "missing-live";
            else if (std::abs(e.baseValue - e.previewValue) <= 1e-9)
                e.role = "already";
            else e.role = "home";
            e.active = slotIndex(fid, attr) >= 0;
            entries.push_back(e);
            if (entries.size() > 8192) return false;
        }
    }
    if (entries.empty()) return false;
    out = std::move(entries);
    return true;
}
void ShowEngine::pushHomeUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    HomeSnapshot snap;
    snap.defaults = homeDefaults_;
    snap.captured = homeCaptured_;
    snap.hasPreview = homeHasPreview_;
    snap.selection = homeSelection_;
    snap.scope = homeScope_;
    snap.entries = homeEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    homeUndo_.push_back(std::move(snap));
    if (homeUndo_.size() > 32) homeUndo_.erase(homeUndo_.begin());
    homeRedo_.clear();
}
void ShowEngine::restoreHomeSnapshot(const HomeSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        if (cloneCaptured_) {
            refreshCloneFlat(); bump(ChangeDomain::Clone);
        }
        if (progdataCaptured_) {
            refreshProgdataFlat(); bump(ChangeDomain::Progdata);
        }
        if (attrdataCaptured_) {
            refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
        }
        if (paldataCaptured_) {
            refreshPaldataFlat(); bump(ChangeDomain::Paldata);
        }
    }
    homeDefaults_ = snap.defaults;
    homeCaptured_ = snap.captured;
    homeHasPreview_ = snap.hasPreview;
    homeSelection_ = snap.selection;
    homeScope_ = snap.scope;
    homeEntries_ = snap.entries;
    refreshHomeFlat();
    bump(ChangeDomain::Home);
}
std::optional<double> ShowEngine::homeDefaultValue(
    const std::string& attribute) const {
    const auto it = homeDefaults_.find(upper(attribute));
    if (it == homeDefaults_.end()) return std::nullopt;
    return it->second;
}
bool ShowEngine::homeSetDefault(const std::string& attribute, double v01) {
    const std::string attr = upper(attribute);
    if (!homeValidDefaultAttribute(attr)) return false;
    if (!std::isfinite(v01) || v01 < 0.0 || v01 > 1.0) return false;
    const auto it = homeDefaults_.find(attr);
    if (it != homeDefaults_.end() && it->second == v01) return true;
    if (it == homeDefaults_.end() && homeDefaults_.size() >= 256)
        return false;
    pushHomeUndo();
    homeDefaults_[attr] = v01;
    homeHasPreview_ = false;  // stale defaults never apply
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeRemoveDefault(const std::string& attribute) {
    const std::string attr = upper(attribute);
    if (!homeDefaults_.count(attr)) return false;
    pushHomeUndo();
    homeDefaults_.erase(attr);
    homeHasPreview_ = false;
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeResetDefaults() {
    if (homeDefaults_ == home::Engine::defaultHomes()) return true;
    pushHomeUndo();
    homeDefaults_ = home::Engine::defaultHomes();
    homeHasPreview_ = false;
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeCapture(const std::vector<int>& selection,
                             const std::string& scope) {
    if (!homeCloneValidSelection(selection) ||
        !homeCloneValidScope(scope))
        return false;
    for (int fid : selection)
        if (fixtureIndex(fid) < 0) return false;  // patched at capture
    // Build against a clean session identity set (no kept rows).
    const bool wasCaptured = homeCaptured_;
    homeCaptured_ = false;
    std::vector<HomeEntry> entries;
    const bool ok = buildHomeEntries(selection, scope, entries);
    homeCaptured_ = wasCaptured;
    if (!ok) return false;
    pushHomeUndo();
    homeCaptured_ = true;
    homeHasPreview_ = true;
    homeSelection_ = selection;
    homeScope_ = scope;
    homeEntries_ = std::move(entries);
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homePreview(const std::string& scope) {
    if (!homeCaptured_ || !homeCloneValidScope(scope)) return false;
    std::vector<HomeEntry> entries;
    if (!buildHomeEntries(homeSelection_, scope, entries)) return false;
    pushHomeUndo();
    homeScope_ = scope;
    homeEntries_ = std::move(entries);
    homeHasPreview_ = true;
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeClearPreview() {
    if (!homeCaptured_ || !homeHasPreview_) return false;
    pushHomeUndo();
    homeHasPreview_ = false;
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeApply() {
    if (!homeCaptured_ || !homeHasPreview_) return false;
    const HomeState st = homeState();
    if (st.staleCount > 0) return false;  // atomic stale guard, all rows
    if (st.changedCount == 0) return true;  // clean no-op
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const HomeEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute}, e.previewValue});
        }
    pushHomeUndo(affected, guard);
    // Transactional write (validated above; identity writes cannot
    // fail): programmer pri 40, fixed changed set only, unpatched
    // rows write identity (re-patch reactivates).
    for (const HomeEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId, e.attribute,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    if (cloneCaptured_) { refreshCloneFlat(); bump(ChangeDomain::Clone); }
    if (progdataCaptured_) {
        refreshProgdataFlat(); bump(ChangeDomain::Progdata);
    }
    if (attrdataCaptured_) {
        refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
    }
    if (paldataCaptured_) {
        refreshPaldataFlat(); bump(ChangeDomain::Paldata);
    }
    // Rebase: base = applied live; preview kept, changed == 0.
    for (HomeEntry& e : homeEntries_) {
        const auto v = programmerValue(e.fixtureId, e.attribute);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
        if (e.previewPresent) e.role = "already";
    }
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeDiscard() {
    if (!homeCaptured_) return false;
    pushHomeUndo();
    homeCaptured_ = false;
    homeHasPreview_ = false;
    homeSelection_.clear();
    homeEntries_.clear();
    refreshHomeFlat();
    bump(ChangeDomain::Home);
    return true;
}
bool ShowEngine::homeUndo() {
    if (homeUndo_.empty()) return false;
    HomeSnapshot snap = homeUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;  // history unchanged, no clobber
    }
    homeUndo_.pop_back();
    HomeSnapshot current;
    current.defaults = homeDefaults_;
    current.captured = homeCaptured_;
    current.hasPreview = homeHasPreview_;
    current.selection = homeSelection_;
    current.scope = homeScope_;
    current.entries = homeEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    homeRedo_.push_back(std::move(current));
    if (homeRedo_.size() > 32) homeRedo_.erase(homeRedo_.begin());
    restoreHomeSnapshot(snap);
    return true;
}
bool ShowEngine::homeRedo() {
    if (homeRedo_.empty()) return false;
    HomeSnapshot snap = homeRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    homeRedo_.pop_back();
    HomeSnapshot current;
    current.defaults = homeDefaults_;
    current.captured = homeCaptured_;
    current.hasPreview = homeHasPreview_;
    current.selection = homeSelection_;
    current.scope = homeScope_;
    current.entries = homeEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    homeUndo_.push_back(std::move(current));
    if (homeUndo_.size() > 32) homeUndo_.erase(homeUndo_.begin());
    restoreHomeSnapshot(snap);
    return true;
}
HomeState ShowEngine::homeState() const {
    HomeState st;
    st.captured = homeCaptured_;
    st.selection = homeSelection_;
    st.scope = homeScope_;
    st.defaults = homeDefaults_;
    st.hasPreview = homeCaptured_ && homeHasPreview_;
    st.canUndo = !homeUndo_.empty();
    st.canRedo = !homeRedo_.empty();
    if (!homeCaptured_) return st;
    st.entries.reserve(homeEntries_.size());
    for (const HomeEntry& stored : homeEntries_) {
        HomeEntry e = homeEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "missing-live") ++st.missingCount;
            if (e.role == "no-home") ++st.noHomeCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::homeStateJson() const {
    const HomeState st = homeState();
    auto optNum = [](bool present, double v) {
        return present ? num(v) : std::string("null");
    };
    std::string out = "{\"captured\":" +
        std::string(st.captured ? "true" : "false");
    out += ",\"scope\":\"" + jsonEscape(st.scope) + "\",\"priority\":40";
    out += ",\"selection\":[";
    for (std::size_t i = 0; i < st.selection.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.selection[i]);
    out += "],\"defaults\":{";
    bool first = true;
    for (const auto& [attr, v] : st.defaults) {
        out += (first ? "" : ",") + std::string("\"") + jsonEscape(attr) +
               "\":" + num(v);
        first = false;
    }
    out += "},\"defaultsCount\":" + std::to_string(st.defaults.size());
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"missing\":" + std::to_string(st.missingCount);
    out += ",\"noHome\":" + std::to_string(st.noHomeCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"persisted\":false,\"defaultsPersisted\":true,\"rows\":[";
    first = true;
    for (const HomeEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"live\":" + optNum(e.livePresent, e.liveValue);
        out += ",\"base\":" + optNum(e.basePresent, e.baseValue);
        out += ",\"home\":" +
               optNum(st.hasPreview && e.previewPresent, e.previewValue);
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":\"" +
               jsonEscape(st.hasPreview ? e.role : std::string()) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::homePreviewValue(
    int fixtureId, const std::string& attribute) const {
    if (!homeCaptured_ || !homeHasPreview_) return std::nullopt;
    const std::string attr = upper(attribute);
    for (const HomeEntry& e : homeEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr)
            return e.previewPresent
                ? std::optional<double>(e.previewValue) : std::nullopt;
    return std::nullopt;
}

// ---------------------------------------------------------------- clone
CloneEntry ShowEngine::cloneEntryComputed(const CloneEntry& stored) const {
    CloneEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    const auto src = programmerValue(cloneSource_, e.attribute);
    e.sourceLivePresent = src.has_value();
    e.sourceLiveValue = src.value_or(0.0);
    e.changed = cloneHasPreview_ && e.previewPresent &&
        e.role != "self" &&
        !alignFanSameState(true, e.previewValue, e.basePresent,
                           e.baseValue);
    e.stale = cloneHasPreview_ &&
        (!alignFanSameState(e.livePresent, e.liveValue, e.basePresent,
                            e.baseValue) ||
         !alignFanSameState(e.sourceLivePresent, e.sourceLiveValue,
                            e.sourceBasePresent, e.sourceBaseValue));
    return e;
}
void ShowEngine::refreshCloneFlat() {
    cloneFlatPresent_.assign(slots_.size(), 0);
    cloneFlatBasePresent_.assign(slots_.size(), 0);
    cloneFlatBaseValues_.assign(slots_.size(), 0.0);
    cloneFlatSourceBasePresent_.assign(slots_.size(), 0);
    cloneFlatSourceBaseValues_.assign(slots_.size(), 0.0);
    cloneFlatPreviewPresent_.assign(slots_.size(), 0);
    cloneFlatPreviewValues_.assign(slots_.size(), 0.0);
    cloneFlatChanged_.assign(slots_.size(), 0);
    cloneFlatStale_.assign(slots_.size(), 0);
    cloneFlatIndex_.assign(slots_.size(), -1);
    cloneFlatRole_.assign(slots_.size(), 0);
    if (!cloneCaptured_) return;
    for (auto& stored : cloneEntries_) {
        const CloneEntry e = cloneEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;
        const std::size_t si = static_cast<std::size_t>(slot);
        cloneFlatPresent_[si] = 1;
        cloneFlatIndex_[si] = e.index;
        cloneFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        cloneFlatBaseValues_[si] = e.baseValue;
        cloneFlatSourceBasePresent_[si] = e.sourceBasePresent ? 1 : 0;
        cloneFlatSourceBaseValues_[si] = e.sourceBaseValue;
        cloneFlatPreviewPresent_[si] =
            (cloneHasPreview_ && e.previewPresent) ? 1 : 0;
        cloneFlatPreviewValues_[si] = e.previewValue;
        cloneFlatChanged_[si] = e.changed ? 1 : 0;
        cloneFlatStale_[si] = e.stale ? 1 : 0;
        cloneFlatRole_[si] = cloneHasPreview_ ? cloneRoleCode(e.role) : 0;
    }
}
bool ShowEngine::buildCloneEntries(int source,
                                   const std::vector<int>& targets,
                                   const std::string& scope,
                                   const std::string& mode,
                                   std::vector<CloneEntry>& out) const {
    std::vector<CloneEntry> entries;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const int fid = targets[i];
        std::vector<std::string> attrs;
        for (const Slot& slot : slots_) {
            if (fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)]
                    .id != fid)
                continue;
            const std::string& attr =
                attributeNames_[static_cast<std::size_t>(slot.attributeId)];
            if (std::find(attrs.begin(), attrs.end(), attr) == attrs.end())
                attrs.push_back(attr);
        }
        if (cloneCaptured_ && source == cloneSource_ &&
            targets == cloneTargets_)
            for (const CloneEntry& old : cloneEntries_)
                if (old.fixtureId == fid &&
                    std::find(attrs.begin(), attrs.end(), old.attribute) ==
                        attrs.end())
                    attrs.push_back(old.attribute);
        for (const std::string& attr : attrs) {
            if (!clone::Engine::inScope(scope, attr)) continue;
            CloneEntry e;
            e.fixtureId = fid;
            e.index = static_cast<int>(i);
            e.attribute = attr;
            const auto live = programmerValue(fid, attr);
            e.basePresent = live.has_value();
            e.baseValue = live.value_or(0.0);
            const auto src = programmerValue(source, attr);
            e.sourceBasePresent = src.has_value();
            e.sourceBaseValue = src.value_or(0.0);
            e.previewPresent = e.sourceBasePresent;
            e.previewValue = e.previewPresent
                ? clone::Engine::clonedValue(mode, attr, e.sourceBaseValue)
                : 0.0;
            if (fid == source) e.role = "self";
            else if (!e.sourceBasePresent) e.role = "no-source";
            else if (!e.basePresent) e.role = "missing-target";
            else if (std::abs(e.baseValue - e.previewValue) <= 1e-9)
                e.role = "already";
            else e.role = "clone";
            e.active = slotIndex(fid, attr) >= 0;
            entries.push_back(e);
            if (entries.size() > 8192) return false;
        }
    }
    if (entries.empty()) return false;
    out = std::move(entries);
    return true;
}
void ShowEngine::pushCloneUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    CloneSnapshot snap;
    snap.captured = cloneCaptured_;
    snap.hasPreview = cloneHasPreview_;
    snap.source = cloneSource_;
    snap.targets = cloneTargets_;
    snap.scope = cloneScope_;
    snap.mode = cloneMode_;
    snap.entries = cloneEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    cloneUndo_.push_back(std::move(snap));
    if (cloneUndo_.size() > 32) cloneUndo_.erase(cloneUndo_.begin());
    cloneRedo_.clear();
}
void ShowEngine::restoreCloneSnapshot(const CloneSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
        if (progdataCaptured_) {
            refreshProgdataFlat(); bump(ChangeDomain::Progdata);
        }
        if (attrdataCaptured_) {
            refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
        }
        if (paldataCaptured_) {
            refreshPaldataFlat(); bump(ChangeDomain::Paldata);
        }
    }
    cloneCaptured_ = snap.captured;
    cloneHasPreview_ = snap.hasPreview;
    cloneSource_ = snap.source;
    cloneTargets_ = snap.targets;
    cloneScope_ = snap.scope;
    cloneMode_ = snap.mode;
    cloneEntries_ = snap.entries;
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
}
bool ShowEngine::cloneCapture(int source,
                              const std::vector<int>& targets,
                              const std::string& scope,
                              const std::string& mode) {
    if (source <= 0 || !homeCloneValidSelection(targets) ||
        !homeCloneValidScope(scope) ||
        (mode != "copy" && mode != "mirror"))
        return false;
    if (fixtureIndex(source) < 0) return false;
    for (int fid : targets)
        if (fixtureIndex(fid) < 0) return false;
    const bool wasCaptured = cloneCaptured_;
    cloneCaptured_ = false;
    std::vector<CloneEntry> entries;
    const bool ok = buildCloneEntries(source, targets, scope, mode, entries);
    cloneCaptured_ = wasCaptured;
    if (!ok) return false;
    pushCloneUndo();
    cloneCaptured_ = true;
    cloneHasPreview_ = true;
    cloneSource_ = source;
    cloneTargets_ = targets;
    cloneScope_ = scope;
    cloneMode_ = mode;
    cloneEntries_ = std::move(entries);
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
    return true;
}
bool ShowEngine::clonePreview(const std::string& scope,
                              const std::string& mode) {
    if (!cloneCaptured_ || !homeCloneValidScope(scope) ||
        (mode != "copy" && mode != "mirror"))
        return false;
    std::vector<CloneEntry> entries;
    if (!buildCloneEntries(cloneSource_, cloneTargets_, scope, mode,
                           entries))
        return false;
    pushCloneUndo();
    cloneScope_ = scope;
    cloneMode_ = mode;
    cloneEntries_ = std::move(entries);
    cloneHasPreview_ = true;
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
    return true;
}
bool ShowEngine::cloneClearPreview() {
    if (!cloneCaptured_ || !cloneHasPreview_) return false;
    pushCloneUndo();
    cloneHasPreview_ = false;
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
    return true;
}
bool ShowEngine::cloneApply() {
    if (!cloneCaptured_ || !cloneHasPreview_) return false;
    const CloneState st = cloneState();
    if (st.staleCount > 0) return false;
    if (st.changedCount == 0) return true;
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const CloneEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute}, e.previewValue});
        }
    pushCloneUndo(affected, guard);
    for (const CloneEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId, e.attribute,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
    if (progdataCaptured_) {
        refreshProgdataFlat(); bump(ChangeDomain::Progdata);
    }
    if (attrdataCaptured_) {
        refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
    }
    if (paldataCaptured_) {
        refreshPaldataFlat(); bump(ChangeDomain::Paldata);
    }
    for (CloneEntry& e : cloneEntries_) {
        const auto v = programmerValue(e.fixtureId, e.attribute);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
        const auto src = programmerValue(cloneSource_, e.attribute);
        e.sourceBasePresent = src.has_value();
        e.sourceBaseValue = src.value_or(0.0);
        if (e.role == "clone" || e.role == "missing-target")
            e.role = "already";
    }
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
    return true;
}
bool ShowEngine::cloneDiscard() {
    if (!cloneCaptured_) return false;
    pushCloneUndo();
    cloneCaptured_ = false;
    cloneHasPreview_ = false;
    cloneSource_ = 0;
    cloneTargets_.clear();
    cloneEntries_.clear();
    refreshCloneFlat();
    bump(ChangeDomain::Clone);
    return true;
}
bool ShowEngine::cloneUndo() {
    if (cloneUndo_.empty()) return false;
    CloneSnapshot snap = cloneUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    cloneUndo_.pop_back();
    CloneSnapshot current;
    current.captured = cloneCaptured_;
    current.hasPreview = cloneHasPreview_;
    current.source = cloneSource_;
    current.targets = cloneTargets_;
    current.scope = cloneScope_;
    current.mode = cloneMode_;
    current.entries = cloneEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    cloneRedo_.push_back(std::move(current));
    if (cloneRedo_.size() > 32) cloneRedo_.erase(cloneRedo_.begin());
    restoreCloneSnapshot(snap);
    return true;
}
bool ShowEngine::cloneRedo() {
    if (cloneRedo_.empty()) return false;
    CloneSnapshot snap = cloneRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    cloneRedo_.pop_back();
    CloneSnapshot current;
    current.captured = cloneCaptured_;
    current.hasPreview = cloneHasPreview_;
    current.source = cloneSource_;
    current.targets = cloneTargets_;
    current.scope = cloneScope_;
    current.mode = cloneMode_;
    current.entries = cloneEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    cloneUndo_.push_back(std::move(current));
    if (cloneUndo_.size() > 32) cloneUndo_.erase(cloneUndo_.begin());
    restoreCloneSnapshot(snap);
    return true;
}
CloneState ShowEngine::cloneState() const {
    CloneState st;
    st.captured = cloneCaptured_;
    st.source = cloneSource_;
    st.targets = cloneTargets_;
    st.scope = cloneScope_;
    st.mode = cloneMode_;
    st.hasPreview = cloneCaptured_ && cloneHasPreview_;
    st.canUndo = !cloneUndo_.empty();
    st.canRedo = !cloneRedo_.empty();
    if (!cloneCaptured_) return st;
    st.entries.reserve(cloneEntries_.size());
    for (const CloneEntry& stored : cloneEntries_) {
        CloneEntry e = cloneEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "missing-target") ++st.missingCount;
            if (e.role == "no-source") ++st.noSourceCount;
            if (e.role == "self") ++st.selfCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::cloneStateJson() const {
    const CloneState st = cloneState();
    auto optNum = [](bool present, double v) {
        return present ? num(v) : std::string("null");
    };
    std::string out = "{\"captured\":" +
        std::string(st.captured ? "true" : "false");
    out += ",\"source\":" + std::to_string(st.source);
    out += ",\"targets\":[";
    for (std::size_t i = 0; i < st.targets.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.targets[i]);
    out += "],\"scope\":\"" + jsonEscape(st.scope) + "\"";
    out += ",\"mode\":\"" + jsonEscape(st.mode) + "\",\"priority\":40";
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"missing\":" + std::to_string(st.missingCount);
    out += ",\"noSource\":" + std::to_string(st.noSourceCount);
    out += ",\"self\":" + std::to_string(st.selfCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"persisted\":false,\"rows\":[";
    bool first = true;
    for (const CloneEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"live\":" + optNum(e.livePresent, e.liveValue);
        out += ",\"base\":" + optNum(e.basePresent, e.baseValue);
        out += ",\"source\":" +
               optNum(st.hasPreview && e.sourceBasePresent,
                      e.sourceBaseValue);
        out += ",\"sourceLive\":" +
               optNum(e.sourceLivePresent, e.sourceLiveValue);
        out += ",\"cloned\":" +
               optNum(st.hasPreview && e.previewPresent, e.previewValue);
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":\"" +
               jsonEscape(st.hasPreview ? e.role : std::string()) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::clonePreviewValue(
    int fixtureId, const std::string& attribute) const {
    if (!cloneCaptured_ || !cloneHasPreview_) return std::nullopt;
    const std::string attr = upper(attribute);
    for (const CloneEntry& e : cloneEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr)
            return e.previewPresent
                ? std::optional<double>(e.previewValue) : std::nullopt;
    return std::nullopt;
}


// ---------------------------------------------------------------- progdata
namespace {
std::string progdataTrim(const std::string& text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}
bool progdataValidUtf8(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) { ++i; continue; }
        std::size_t extra = 0;
        std::uint32_t value = 0;
        if ((c & 0xe0) == 0xc0) { extra = 1; value = c & 0x1f; }
        else if ((c & 0xf0) == 0xe0) { extra = 2; value = c & 0x0f; }
        else if ((c & 0xf8) == 0xf0) { extra = 3; value = c & 0x07; }
        else return false;
        if (i + extra >= text.size()) return false;
        for (std::size_t j = 1; j <= extra; ++j) {
            const auto cc = static_cast<unsigned char>(text[i + j]);
            if ((cc & 0xc0) != 0x80) return false;
            value = (value << 6) | (cc & 0x3f);
        }
        const std::uint32_t minimum =
            extra == 1 ? 0x80 : extra == 2 ? 0x800 : 0x10000;
        if (value < minimum || value > 0x10ffff ||
            (value >= 0xd800 && value <= 0xdfff))
            return false;
        i += extra + 1;
    }
    return true;
}
bool progdataValidName(const std::string& name, std::size_t cap) {
    if (name.empty() || name.size() > cap) return false;
    if (!progdataValidUtf8(name)) return false;
    for (const unsigned char c : name)
        if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool progdataValidId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (const char c : id) {
        const bool ok = (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                        c == '.';
        if (!ok) return false;
    }
    return true;
}
bool progdataValidAttribute(const std::string& attr) {
    if (attr.empty() || attr.size() > 64) return false;
    for (const char c : attr) {
        const bool ok = (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
    }
    return true;
}
std::string progdataAttribute(const std::string& attribute) {
    return upper(progdataTrim(attribute));
}
// Canonicalize a value map: trim+uppercase attribute keys; a
// normalization collision with a different value refuses the whole
// edit/import (map order never picks a winner), equal values merge.
bool progdataCanonicalValues(
    const std::map<std::string, std::int32_t, std::less<>>& in,
    std::map<std::string, std::int32_t, std::less<>>& out) {
    out.clear();
    if (in.size() > 64) return false;
    for (const auto& [attr, value] : in) {
        const std::string key = progdataAttribute(attr);
        if (!progdataValidAttribute(key) || value < 0 || value > 255)
            return false;
        const auto [it, inserted] = out.emplace(key, value);
        if (!inserted && it->second != value) return false;
    }
    return true;
}
bool progdataCanonicalFixtures(std::vector<progdata::FixtureId>& fixtures) {
    if (fixtures.size() > 512) return false;
    for (const auto fixture : fixtures)
        if (fixture == 0 || fixture > 100000) return false;
    std::sort(fixtures.begin(), fixtures.end());
    fixtures.erase(std::unique(fixtures.begin(), fixtures.end()),
                   fixtures.end());
    return true;
}
template <typename Item>
bool progdataCanonicalItems(std::map<std::string, Item, std::less<>>& items) {
    if (items.size() > 256) return false;
    std::map<std::string, Item, std::less<>> out;
    for (auto& [id, item] : items) {
        item.id = progdataTrim(item.id);
        item.name = progdataTrim(item.name);
        if (item.id != progdataTrim(id) || !progdataValidId(item.id) ||
            !progdataValidName(item.name, 128) ||
            !progdataCanonicalFixtures(item.fixtures))
            return false;
        if (!out.emplace(item.id, item).second) return false;
    }
    items = std::move(out);
    return true;
}
int progdataRoleCode(const std::string& role) {
    if (role == "apply") return 1;
    if (role == "already") return 2;
    if (role == "missing-live") return 3;
    if (role == "missing-slot") return 4;
    return 0;
}
}  // namespace

namespace {
bool progdataCanonicalize(progdata::Profile& profile) {
    profile.name = progdataTrim(profile.name);
    if (!progdataValidName(profile.name, 128)) return false;
    // Registry maps are private to the core: rebuild through its
    // register API so canonical items replace the raw ones.
    progdata::Registry registry;
    {
        auto groups = profile.registry.groups();
        // Canonicalize copies first (validation before any swap).
        std::map<std::string, progdata::Group, std::less<>> items;
        for (const auto& [id, group] : groups) items[id] = group;
        if (!progdataCanonicalItems(items)) return false;
        for (const auto& [id, group] : items)
            if (!registry.register_group(group).ok) return false;
    }
    {
        std::map<std::string, progdata::Selection, std::less<>> items;
        for (const auto& [id, selection] : profile.registry.selections())
            items[id] = selection;
        if (!progdataCanonicalItems(items)) return false;
        for (const auto& [id, selection] : items)
            if (!registry.register_selection(selection).ok) return false;
    }
    if (profile.templates.size() > 256) return false;
    std::map<std::string, progdata::Preset, std::less<>> templates;
    for (auto& [id, item] : profile.templates) {
        item.id = progdataTrim(item.id);
        item.name = progdataTrim(item.name);
        if (item.id != progdataTrim(id) || !progdataValidId(item.id) ||
            !progdataValidName(item.name, 128))
            return false;
        std::map<std::string, std::int32_t, std::less<>> values;
        if (!progdataCanonicalValues(item.values, values)) return false;
        item.values = std::move(values);
        if (!templates.emplace(item.id, item).second) return false;
    }
    if (profile.programmer.size() > 8192) return false;
    std::map<std::pair<progdata::FixtureId, std::string>, std::int32_t>
        stored;
    for (const auto& [key, value] : profile.programmer) {
        const std::string attr = progdataAttribute(key.second);
        if (key.first == 0 || key.first > 100000 ||
            !progdataValidAttribute(attr) || value < 0 || value > 255)
            return false;
        const auto [it, inserted] =
            stored.emplace(std::make_pair(key.first, attr), value);
        if (!inserted && it->second != value) return false;
    }
    profile.registry = std::move(registry);
    profile.templates = std::move(templates);
    profile.programmer = std::move(stored);
    return progdata::encode_profile(profile).ok;
}
std::string progdataHexEncode(const std::string& value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(value.size() * 2);
    for (const unsigned char ch : value) {
        out.push_back(digits[ch >> 4]);
        out.push_back(digits[ch & 0x0f]);
    }
    return out;
}
bool progdataHexDecode(const std::string& text, std::string& out) {
    if (text.size() % 2 != 0) return false;
    out.clear();
    out.reserve(text.size() / 2);
    auto digit = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = digit(text[i]);
        const int low = digit(text[i + 1]);
        if (high < 0 || low < 0) return false;
        out.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

}  // namespace

bool ShowEngine::commitProgdataProfile(progdata::Profile candidate) {
    if (!progdataCanonicalize(candidate)) return false;
    const auto before = progdata::encode_profile(progdataProfile_);
    const auto after = progdata::encode_profile(candidate);
    if (!before.ok || !after.ok) return false;
    if (before.data == after.data) return true;  // identical no-op
    progdataUndo_.push_back(progdataProfile_);
    if (progdataUndo_.size() > 32) progdataUndo_.erase(progdataUndo_.begin());
    progdataRedo_.clear();
    progdataProfile_ = std::move(candidate);
    if (progdataCaptured_) progdataHasPreview_ = false;  // invalidate
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
void ShowEngine::clearProgdataSession() {
    progdataCaptured_ = false;
    progdataHasPreview_ = false;
    progdataEntries_.clear();
}
namespace {
std::vector<progdata::FixtureId> progdataFixtureIds(
    const std::vector<int>& fixtures) {
    std::vector<progdata::FixtureId> out;
    out.reserve(fixtures.size());
    for (const int fixture : fixtures)
        out.push_back(fixture < 0
                          ? 0
                          : static_cast<progdata::FixtureId>(fixture));
    return out;
}
}  // namespace
bool ShowEngine::progdataAddGroup(const std::string& id,
                                  const std::string& name,
                                  const std::vector<int>& fixtures) {
    if (progdataProfile_.registry.find_group(progdataTrim(id)))
        return false;
    progdata::Profile candidate = progdataProfile_;
    if (!candidate.registry
             .register_group(progdata::Group{
                 progdataTrim(id), progdataTrim(name),
                 progdataFixtureIds(fixtures)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataReplaceGroup(const std::string& id,
                                      const std::string& name,
                                      const std::vector<int>& fixtures) {
    const std::string gid = progdataTrim(id);
    if (!progdataProfile_.registry.find_group(gid)) return false;
    progdata::Profile candidate = progdataProfile_;
    candidate.registry.erase_group(gid);
    if (!candidate.registry
             .register_group(progdata::Group{gid, progdataTrim(name),
                                             progdataFixtureIds(fixtures)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataRemoveGroup(const std::string& id) {
    progdata::Profile candidate = progdataProfile_;
    if (!candidate.registry.erase_group(progdataTrim(id))) return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataAddSelection(const std::string& id,
                                      const std::string& name,
                                      const std::vector<int>& fixtures) {
    if (progdataProfile_.registry.find_selection(progdataTrim(id)))
        return false;
    progdata::Profile candidate = progdataProfile_;
    if (!candidate.registry
             .register_selection(progdata::Selection{
                 progdataTrim(id), progdataTrim(name),
                 progdataFixtureIds(fixtures)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataReplaceSelection(
    const std::string& id, const std::string& name,
    const std::vector<int>& fixtures) {
    const std::string sid = progdataTrim(id);
    if (!progdataProfile_.registry.find_selection(sid)) return false;
    progdata::Profile candidate = progdataProfile_;
    candidate.registry.erase_selection(sid);
    if (!candidate.registry
             .register_selection(progdata::Selection{
                 sid, progdataTrim(name), progdataFixtureIds(fixtures)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataRemoveSelection(const std::string& id) {
    progdata::Profile candidate = progdataProfile_;
    if (!candidate.registry.erase_selection(progdataTrim(id)))
        return false;
    return commitProgdataProfile(std::move(candidate));
}
namespace {
std::map<std::string, std::int32_t, std::less<>> progdataIntValues(
    const std::map<std::string, int>& values) {
    std::map<std::string, std::int32_t, std::less<>> out;
    for (const auto& [attr, value] : values)
        out[attr] = static_cast<std::int32_t>(value);
    return out;
}
}  // namespace
bool ShowEngine::progdataAddTemplate(
    const std::string& id, const std::string& name,
    const std::map<std::string, int>& values) {
    if (progdata::find_template(progdataProfile_, progdataTrim(id)))
        return false;
    progdata::Profile candidate = progdataProfile_;
    if (!progdata::register_template(
             candidate,
             progdata::Preset{progdataTrim(id), progdataTrim(name),
                              progdataIntValues(values)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataReplaceTemplate(
    const std::string& id, const std::string& name,
    const std::map<std::string, int>& values) {
    const std::string tid = progdataTrim(id);
    if (!progdata::find_template(progdataProfile_, tid)) return false;
    progdata::Profile candidate = progdataProfile_;
    progdata::erase_template(candidate, tid);
    if (!progdata::register_template(
             candidate, progdata::Preset{tid, progdataTrim(name),
                                         progdataIntValues(values)})
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataRemoveTemplate(const std::string& id) {
    progdata::Profile candidate = progdataProfile_;
    if (!progdata::erase_template(candidate, progdataTrim(id)))
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataApplyTemplateToStored(
    const std::string& templateId, const std::vector<int>& fixtures) {
    const auto* item =
        progdata::find_template(progdataProfile_, progdataTrim(templateId));
    if (!item || item->values.empty() || fixtures.empty() ||
        fixtures.size() > 512)
        return false;
    for (const int fixture : fixtures)
        if (fixture <= 0 || fixture > 100000) return false;
    progdata::Profile candidate = progdataProfile_;
    if (!progdata::apply_template(candidate, progdataTrim(templateId),
                                  progdataFixtureIds(fixtures))
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataApplyTemplateGroupToStored(
    const std::string& templateId, const std::string& groupId) {
    const auto* group =
        progdataProfile_.registry.find_group(progdataTrim(groupId));
    if (!group || group->fixtures.empty()) return false;
    std::vector<int> fixtures;
    for (const auto fixture : group->fixtures)
        fixtures.push_back(static_cast<int>(fixture));
    return progdataApplyTemplateToStored(templateId, fixtures);
}
bool ShowEngine::progdataApplyTemplateSelectionToStored(
    const std::string& templateId, const std::string& selectionId) {
    const auto* selection = progdataProfile_.registry.find_selection(
        progdataTrim(selectionId));
    if (!selection || selection->fixtures.empty()) return false;
    std::vector<int> fixtures;
    for (const auto fixture : selection->fixtures)
        fixtures.push_back(static_cast<int>(fixture));
    return progdataApplyTemplateToStored(templateId, fixtures);
}
bool ShowEngine::progdataSetStoredValue(int fixtureId,
                                        const std::string& attribute,
                                        int value) {
    if (fixtureId <= 0 || fixtureId > 100000) return false;
    progdata::Profile candidate = progdataProfile_;
    if (!progdata::set_programmer_value(
             candidate, static_cast<progdata::FixtureId>(fixtureId),
             progdataAttribute(attribute),
             static_cast<std::int32_t>(value))
             .ok)
        return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataRemoveStoredValue(int fixtureId,
                                           const std::string& attribute) {
    if (fixtureId <= 0 || fixtureId > 100000) return false;
    progdata::Profile candidate = progdataProfile_;
    const auto key = std::make_pair(
        static_cast<progdata::FixtureId>(fixtureId),
        progdataAttribute(attribute));
    if (candidate.programmer.erase(key) == 0) return false;
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataClearStoredValues() {
    progdata::Profile candidate = progdataProfile_;
    progdata::clear_programmer(candidate);
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataSetProfileName(const std::string& name) {
    progdata::Profile candidate = progdataProfile_;
    candidate.name = progdataTrim(name);
    return commitProgdataProfile(std::move(candidate));
}
bool ShowEngine::progdataImportProfile(const std::string& encoded) {
    if (encoded.size() > 1024 * 1024) return false;
    auto decoded = progdata::decode_profile(encoded);
    if (!decoded.ok) return false;
    return commitProgdataProfile(std::move(decoded.profile));
}
std::string ShowEngine::progdataExportProfile() const {
    const auto encoded = progdata::encode_profile(progdataProfile_);
    return encoded.ok ? encoded.data : std::string();
}
namespace {
bool progdataValidSearch(int fixture, int minCount, int maxCount,
                         int sortIdx) {
    return fixture >= -1 && fixture <= 100000 && minCount >= -1 &&
           minCount <= 512 && maxCount >= -1 && maxCount <= 512 &&
           sortIdx >= 0 && sortIdx <= 2 &&
           (minCount < 0 || maxCount < 0 || minCount <= maxCount);
}
}  // namespace
bool ShowEngine::progdataSearchGroups(const std::string& text, int fixture,
                                      int minCount, int maxCount,
                                      int sortIdx, bool descending) {
    if (!progdataValidSearch(fixture, minCount, maxCount, sortIdx) ||
        text.size() > 128)
        return false;
    progdataGroupQuery_ = progdataTrim(text);
    progdataGroupFixture_ = fixture;
    progdataGroupMin_ = minCount;
    progdataGroupMax_ = maxCount;
    progdataGroupSort_ = sortIdx;
    progdataGroupDesc_ = descending;
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataSearchSelections(const std::string& text,
                                          int fixture, int minCount,
                                          int maxCount, int sortIdx,
                                          bool descending) {
    if (!progdataValidSearch(fixture, minCount, maxCount, sortIdx) ||
        text.size() > 128)
        return false;
    progdataSelectionQuery_ = progdataTrim(text);
    progdataSelectionFixture_ = fixture;
    progdataSelectionMin_ = minCount;
    progdataSelectionMax_ = maxCount;
    progdataSelectionSort_ = sortIdx;
    progdataSelectionDesc_ = descending;
    bump(ChangeDomain::Progdata);
    return true;
}
ProgdataEntry ShowEngine::progdataEntryComputed(
    const ProgdataEntry& stored) const {
    ProgdataEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.changed = progdataHasPreview_ && e.active &&
        !alignFanSameState(true, e.previewValue, e.basePresent,
                           e.baseValue);
    e.stale = progdataHasPreview_ &&
        (e.active != e.baseActive ||
         !alignFanSameState(e.livePresent, e.liveValue, e.basePresent,
                            e.baseValue));
    return e;
}
void ShowEngine::refreshProgdataFlat() {
    progdataFlatPresent_.assign(slots_.size(), 0);
    progdataFlatBasePresent_.assign(slots_.size(), 0);
    progdataFlatBaseValues_.assign(slots_.size(), 0.0);
    progdataFlatPreviewPresent_.assign(slots_.size(), 0);
    progdataFlatPreviewValues_.assign(slots_.size(), 0.0);
    progdataFlatChanged_.assign(slots_.size(), 0);
    progdataFlatStale_.assign(slots_.size(), 0);
    progdataFlatIndex_.assign(slots_.size(), -1);
    progdataFlatRole_.assign(slots_.size(), 0);
    progdataFlatStored_.assign(slots_.size(), 0);
    if (!progdataCaptured_) return;
    for (auto& stored : progdataEntries_) {
        const ProgdataEntry e = progdataEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;  // missing-slot: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        progdataFlatPresent_[si] = 1;
        progdataFlatIndex_[si] = e.index;
        progdataFlatStored_[si] = e.storedValue;
        progdataFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        progdataFlatBaseValues_[si] = e.baseValue;
        progdataFlatPreviewPresent_[si] = progdataHasPreview_ ? 1 : 0;
        progdataFlatPreviewValues_[si] = e.previewValue;
        progdataFlatChanged_[si] = e.changed ? 1 : 0;
        progdataFlatStale_[si] = e.stale ? 1 : 0;
        progdataFlatRole_[si] =
            progdataHasPreview_ ? progdataRoleCode(e.role) : 0;
    }
}
bool ShowEngine::buildProgdataEntries(
    std::vector<ProgdataEntry>& out) const {
    if (progdataProfile_.programmer.empty() ||
        progdataProfile_.programmer.size() > 8192)
        return false;
    std::vector<ProgdataEntry> entries;
    entries.reserve(progdataProfile_.programmer.size());
    int index = -1;
    int lastFixture = -1;
    for (const auto& [key, value] : progdataProfile_.programmer) {
        const int fixtureId = static_cast<int>(key.first);
        if (fixtureId != lastFixture) {
            ++index;
            lastFixture = fixtureId;
        }
        ProgdataEntry e;
        e.fixtureId = fixtureId;
        e.index = index;
        e.attribute = key.second;
        e.storedValue = value;
        const auto live = programmerValue(fixtureId, e.attribute);
        e.basePresent = live.has_value();
        e.baseValue = live.value_or(0.0);
        e.baseActive = slotIndex(fixtureId, e.attribute) >= 0;
        e.active = e.baseActive;
        e.previewValue = value / 255.0;
        if (!e.active) e.role = "missing-slot";
        else if (!e.basePresent) e.role = "missing-live";
        else if (std::abs(e.baseValue - e.previewValue) <= 1e-9)
            e.role = "already";
        else e.role = "apply";
        entries.push_back(e);
    }
    out = std::move(entries);
    return true;
}
void ShowEngine::pushProgdataSessionUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    ProgdataSnapshot snap;
    snap.captured = progdataCaptured_;
    snap.hasPreview = progdataHasPreview_;
    snap.entries = progdataEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    progdataSessionUndo_.push_back(std::move(snap));
    if (progdataSessionUndo_.size() > 32)
        progdataSessionUndo_.erase(progdataSessionUndo_.begin());
    progdataSessionRedo_.clear();
}
void ShowEngine::restoreProgdataSnapshot(const ProgdataSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
        if (cloneCaptured_) {
            refreshCloneFlat(); bump(ChangeDomain::Clone);
        }
        if (attrdataCaptured_) {
            refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
        }
        if (paldataCaptured_) {
            refreshPaldataFlat(); bump(ChangeDomain::Paldata);
        }
    }
    progdataCaptured_ = snap.captured;
    progdataHasPreview_ = snap.hasPreview;
    progdataEntries_ = snap.entries;
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
}
bool ShowEngine::progdataCaptureStored() {
    std::vector<ProgdataEntry> entries;
    if (!buildProgdataEntries(entries)) return false;
    pushProgdataSessionUndo();
    progdataCaptured_ = true;
    progdataHasPreview_ = true;
    progdataEntries_ = std::move(entries);
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataPreview() {
    if (!progdataCaptured_) return false;
    std::vector<ProgdataEntry> entries;
    if (!buildProgdataEntries(entries)) return false;
    pushProgdataSessionUndo();
    progdataEntries_ = std::move(entries);
    progdataHasPreview_ = true;
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataClearPreview() {
    if (!progdataCaptured_ || !progdataHasPreview_) return false;
    pushProgdataSessionUndo();
    progdataHasPreview_ = false;
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataApply() {
    if (!progdataCaptured_ || !progdataHasPreview_) return false;
    const ProgdataState st = progdataState();
    if (st.staleCount > 0) return false;  // atomic stale guard, all rows
    if (st.changedCount == 0) return true;  // clean no-op
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const ProgdataEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute}, e.previewValue});
        }
    pushProgdataSessionUndo(affected, guard);
    // Transactional write (validated above; identity writes cannot
    // fail): programmer pri 40, changed writable rows only.
    // Missing-slot rows are never written; stored profile untouched.
    for (const ProgdataEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId, e.attribute,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
    if (cloneCaptured_) { refreshCloneFlat(); bump(ChangeDomain::Clone); }
    if (attrdataCaptured_) {
        refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
    }
    if (paldataCaptured_) {
        refreshPaldataFlat(); bump(ChangeDomain::Paldata);
    }
    // Rebase: base = applied live; preview kept, changed == 0.
    for (ProgdataEntry& e : progdataEntries_) {
        const auto v = programmerValue(e.fixtureId, e.attribute);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
        e.baseActive = slotIndex(e.fixtureId, e.attribute) >= 0;
        if (e.role == "apply" || e.role == "missing-live")
            e.role = "already";
    }
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataDiscard() {
    if (!progdataCaptured_) return false;
    pushProgdataSessionUndo();
    clearProgdataSession();
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataSessionUndo() {
    if (progdataSessionUndo_.empty()) return false;
    ProgdataSnapshot snap = progdataSessionUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;  // history unchanged, no clobber
    }
    progdataSessionUndo_.pop_back();
    ProgdataSnapshot current;
    current.captured = progdataCaptured_;
    current.hasPreview = progdataHasPreview_;
    current.entries = progdataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    progdataSessionRedo_.push_back(std::move(current));
    if (progdataSessionRedo_.size() > 32)
        progdataSessionRedo_.erase(progdataSessionRedo_.begin());
    restoreProgdataSnapshot(snap);
    return true;
}
bool ShowEngine::progdataSessionRedo() {
    if (progdataSessionRedo_.empty()) return false;
    ProgdataSnapshot snap = progdataSessionRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    progdataSessionRedo_.pop_back();
    ProgdataSnapshot current;
    current.captured = progdataCaptured_;
    current.hasPreview = progdataHasPreview_;
    current.entries = progdataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    progdataSessionUndo_.push_back(std::move(current));
    if (progdataSessionUndo_.size() > 32)
        progdataSessionUndo_.erase(progdataSessionUndo_.begin());
    restoreProgdataSnapshot(snap);
    return true;
}
bool ShowEngine::progdataUndo() {
    if (progdataUndo_.empty()) return false;
    progdataRedo_.push_back(progdataProfile_);
    if (progdataRedo_.size() > 32) progdataRedo_.erase(progdataRedo_.begin());
    progdataProfile_ = progdataUndo_.back();
    progdataUndo_.pop_back();
    if (progdataCaptured_) progdataHasPreview_ = false;
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
bool ShowEngine::progdataRedo() {
    if (progdataRedo_.empty()) return false;
    progdataUndo_.push_back(progdataProfile_);
    if (progdataUndo_.size() > 32) progdataUndo_.erase(progdataUndo_.begin());
    progdataProfile_ = progdataRedo_.back();
    progdataRedo_.pop_back();
    if (progdataCaptured_) progdataHasPreview_ = false;
    refreshProgdataFlat();
    bump(ChangeDomain::Progdata);
    return true;
}
ProgdataState ShowEngine::progdataState() const {
    ProgdataState st;
    st.captured = progdataCaptured_;
    st.hasPreview = progdataCaptured_ && progdataHasPreview_;
    st.profile = progdataProfile_;
    st.canUndo = !progdataUndo_.empty();
    st.canRedo = !progdataRedo_.empty();
    st.canSessionUndo = !progdataSessionUndo_.empty();
    st.canSessionRedo = !progdataSessionRedo_.empty();
    if (!progdataCaptured_) return st;
    st.entries.reserve(progdataEntries_.size());
    for (const ProgdataEntry& stored : progdataEntries_) {
        ProgdataEntry e = progdataEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "missing-live") ++st.missingLiveCount;
            if (e.role == "missing-slot") ++st.missingSlotCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::progdataStateJson() const {
    const ProgdataState st = progdataState();
    auto filter = [](const std::string& text, int fixture, int minCount,
                     int maxCount) {
        progdata::SearchFilter f;
        f.text = text;
        if (fixture >= 0)
            f.fixture = static_cast<progdata::FixtureId>(fixture);
        if (minCount >= 0) f.min_fixtures = static_cast<std::size_t>(minCount);
        if (maxCount >= 0) f.max_fixtures = static_cast<std::size_t>(maxCount);
        return f;
    };
    auto sortField = [](int idx) {
        return idx == 0 ? progdata::SortField::id
             : idx == 2 ? progdata::SortField::fixture_count
                        : progdata::SortField::name;
    };
    const auto groups = progdataProfile_.registry.search_groups(
        filter(progdataGroupQuery_, progdataGroupFixture_,
               progdataGroupMin_, progdataGroupMax_),
        sortField(progdataGroupSort_),
        progdataGroupDesc_ ? progdata::SortDirection::descending
                           : progdata::SortDirection::ascending);
    const auto selections = progdataProfile_.registry.search_selections(
        filter(progdataSelectionQuery_, progdataSelectionFixture_,
               progdataSelectionMin_, progdataSelectionMax_),
        sortField(progdataSelectionSort_),
        progdataSelectionDesc_ ? progdata::SortDirection::descending
                               : progdata::SortDirection::ascending);
    const auto encoded = progdata::encode_profile(progdataProfile_);
    const bool codecOk = encoded.ok &&
        progdata::decode_profile(encoded.data).ok &&
        progdata::encode_profile(
            progdata::decode_profile(encoded.data).profile)
                .data == encoded.data;
    auto itemJson = [](const auto& item) {
        std::string j = "{\"id\":\"" + jsonEscape(item.id) +
                        "\",\"name\":\"" + jsonEscape(item.name) +
                        "\",\"fixturesCsv\":\"";
        for (std::size_t i = 0; i < item.fixtures.size(); ++i)
            j += (i ? "," : "") + std::to_string(item.fixtures[i]);
        j += "\",\"fixtureCount\":" +
             std::to_string(item.fixtures.size()) + ",\"fixtures\":[";
        for (std::size_t i = 0; i < item.fixtures.size(); ++i)
            j += (i ? "," : "") + std::to_string(item.fixtures[i]);
        return j + "]}";
    };
    std::string out = "{\"engine\":true,\"priority\":40";
    out += ",\"groupCount\":" +
           std::to_string(progdataProfile_.registry.groups().size());
    out += ",\"shownGroups\":" + std::to_string(groups.size());
    out += ",\"selectionCount\":" +
           std::to_string(progdataProfile_.registry.selections().size());
    out += ",\"shownSelections\":" + std::to_string(selections.size());
    out += ",\"templateCount\":" +
           std::to_string(progdataProfile_.templates.size());
    out += ",\"valueCount\":" +
           std::to_string(progdataProfile_.programmer.size());
    out += ",\"profileName\":\"" + jsonEscape(progdataProfile_.name) + "\"";
    out += ",\"profileBytes\":" +
           std::to_string(encoded.ok ? encoded.data.size() : 0);
    out += ",\"profileExport\":\"" +
           jsonEscape(encoded.ok ? encoded.data : std::string()) + "\"";
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"groups\":[";
    bool first = true;
    for (const auto& group : groups) {
        if (!first) out += ",";
        first = false;
        out += itemJson(group);
    }
    out += "],\"selections\":[";
    first = true;
    for (const auto& selection : selections) {
        if (!first) out += ",";
        first = false;
        out += itemJson(selection);
    }
    out += "],\"templates\":[";
    first = true;
    for (const auto& [id, item] : progdataProfile_.templates) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(id) + "\",\"name\":\"" +
               jsonEscape(item.name) + "\",\"valuesText\":\"";
        bool firstValue = true;
        for (const auto& [attr, value] : item.values) {
            out += (firstValue ? "" : ", ") + jsonEscape(attr) + "=" +
                   std::to_string(value);
            firstValue = false;
        }
        out += "\",\"values\":{";
        firstValue = true;
        for (const auto& [attr, value] : item.values) {
            out += (firstValue ? "" : ",") + std::string("\"") +
                   jsonEscape(attr) + "\":" + std::to_string(value);
            firstValue = false;
        }
        out += "}}";
    }
    out += "],\"values\":[";
    first = true;
    for (const auto& [key, value] : progdataProfile_.programmer) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(key.first) +
               ",\"attribute\":\"" + jsonEscape(key.second) +
               "\",\"value\":" + std::to_string(value) + "}";
    }
    out += "],\"captured\":" +
           std::string(st.captured ? "true" : "false");
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"missingLive\":" + std::to_string(st.missingLiveCount);
    out += ",\"missingSlot\":" + std::to_string(st.missingSlotCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"persisted\":true,\"sessionPersisted\":false,\"rows\":[";
    first = true;
    for (const ProgdataEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"stored\":" + std::to_string(e.storedValue);
        out += ",\"live\":" +
               (e.livePresent ? num(e.liveValue) : std::string("null"));
        out += ",\"base\":" +
               (e.basePresent ? num(e.baseValue) : std::string("null"));
        out += ",\"preview\":" +
               (st.hasPreview ? num(e.previewValue)
                              : std::string("null"));
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":\"" +
               jsonEscape(st.hasPreview ? e.role : std::string()) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::progdataPreviewValue(
    int fixtureId, const std::string& attribute) const {
    if (!progdataCaptured_ || !progdataHasPreview_) return std::nullopt;
    const std::string attr = upper(attribute);
    for (const ProgdataEntry& e : progdataEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr)
            return e.previewValue;
    return std::nullopt;
}


// ---------------------------------------------------------------- attrdata
namespace {
bool attrdataValidLabel(const std::string& label) {
    if (label.size() > 128 || !progdataValidUtf8(label)) return false;
    for (const unsigned char c : label)
        if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool attrdataValidUnit(const std::string& unit) {
    if (unit.size() > 32) return false;
    for (const char c : unit) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '%' || c == '/' ||
                        c == '_' || c == '.' || c == '-';
        if (!ok) return false;
    }
    return true;
}
bool attrdataCanonicalAttribute(attrdata::Attribute& attribute) {
    attribute.id = progdataTrim(attribute.id);
    attribute.label = progdataTrim(attribute.label);
    attribute.unit = progdataTrim(attribute.unit);
    return progdataValidId(attribute.id) &&
           attrdataValidLabel(attribute.label) &&
           attrdataValidUnit(attribute.unit) &&
           attrdata::valid(attribute);
}
bool attrdataCanonicalCatalog(attrdata::Catalog& catalog) {
    const auto items = catalog.all();
    if (items.size() > 256) return false;
    attrdata::Catalog rebuilt;
    for (auto item : items) {
        item.id = progdataTrim(item.id);
        item.name = progdataTrim(item.name);
        if (!progdataValidId(item.id) ||
            !progdataValidName(item.name, 128) ||
            item.attributes.empty() || item.attributes.size() > 64 ||
            rebuilt.find(item.id) != nullptr)
            return false;
        std::map<std::string, bool> seen;
        for (auto& attribute : item.attributes) {
            if (!attrdataCanonicalAttribute(attribute) ||
                !seen.emplace(attribute.id, true).second)
                return false;
        }
        if (!rebuilt.save(item)) return false;
    }
    catalog = std::move(rebuilt);
    return true;
}
std::string attrdataNum(double value) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", value);
    return buf;
}
std::string attrdataNumShort(double value) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", value);
    return buf;
}
std::string attrdataValueCsv(const attrdata::Value& value) {
    if (const auto* scalar = std::get_if<double>(&value))
        return attrdataNum(*scalar);
    if (const auto* color = std::get_if<attrdata::Color>(&value))
        return std::to_string(color->r) + "," + std::to_string(color->g) +
               "," + std::to_string(color->b) + "," +
               std::to_string(color->w);
    if (const auto* beam = std::get_if<attrdata::Beam>(&value))
        return attrdataNum(beam->pan) + "," + attrdataNum(beam->tilt) +
               "," + attrdataNum(beam->zoom) + "," +
               attrdataNum(beam->focus) + "," + attrdataNum(beam->iris) +
               "," + attrdataNum(beam->shutter);
    const auto& depth = std::get<attrdata::Depth>(value);
    return attrdataNum(depth.near_mm) + "," + attrdataNum(depth.far_mm) +
           "," + attrdataNum(depth.focus_mm);
}
std::string attrdataValueText(const attrdata::Attribute& attribute) {
    if (const auto* scalar = std::get_if<double>(&attribute.value))
        return attrdataNumShort(*scalar) +
               (attribute.unit.empty() ? "" : " " + attribute.unit);
    if (const auto* color = std::get_if<attrdata::Color>(&attribute.value))
        return "R" + std::to_string(color->r) + " G" +
               std::to_string(color->g) + " B" + std::to_string(color->b) +
               " W" + std::to_string(color->w);
    if (const auto* beam = std::get_if<attrdata::Beam>(&attribute.value))
        return "pan " + attrdataNumShort(beam->pan) + " tilt " +
               attrdataNumShort(beam->tilt) + " zoom " +
               attrdataNumShort(beam->zoom) + " focus " +
               attrdataNumShort(beam->focus) + " iris " +
               attrdataNumShort(beam->iris) + " shutter " +
               attrdataNumShort(beam->shutter);
    const auto& depth = std::get<attrdata::Depth>(attribute.value);
    return "near " + attrdataNumShort(depth.near_mm) + " focus " +
           attrdataNumShort(depth.focus_mm) + " far " +
           attrdataNumShort(depth.far_mm) + " mm";
}
std::string attrdataHexColor(const attrdata::Color& color) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", color.r, color.g,
                  color.b);
    return buf;
}
std::string attrdataEsc(const std::string& text) {
    std::string out;
    for (const unsigned char ch : text) {
        const bool safe = (ch >= 'A' && ch <= 'Z') ||
                          (ch >= 'a' && ch <= 'z') ||
                          (ch >= '0' && ch <= '9') || ch == '.' ||
                          ch == '_' || ch == '-';
        if (safe) {
            out.push_back(static_cast<char>(ch));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", ch);
            out += buf;
        }
    }
    return out;
}
bool attrdataUnesc(const std::string& text, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            out.push_back(text[i]);
            continue;
        }
        if (i + 2 >= text.size()) return false;
        auto digit = [](char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        const int high = digit(text[i + 1]);
        const int low = digit(text[i + 2]);
        if (high < 0 || low < 0) return false;
        out.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return true;
}
std::vector<std::string> attrdataSplit(const std::string& text,
                                       char delimiter) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(delimiter, start);
        if (end == std::string::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}
bool attrdataParseDouble(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0' && std::isfinite(out);
}
bool attrdataParseValue(const std::string& kind, const std::string& csv,
                        attrdata::Value& out) {
    const auto parts = attrdataSplit(csv, ',');
    auto doubles = [&](std::size_t count, double* values) {
        if (parts.size() != count) return false;
        for (std::size_t i = 0; i < count; ++i)
            if (!attrdataParseDouble(parts[i], values[i])) return false;
        return true;
    };
    if (kind == "scalar") {
        double value = 0.0;
        if (!doubles(1, &value)) return false;
        out = value;
    } else if (kind == "color") {
        if (parts.size() != 4) return false;
        std::array<unsigned int, 4> channels{};
        for (std::size_t i = 0; i < 4; ++i) {
            char* end = nullptr;
            const long value = std::strtol(parts[i].c_str(), &end, 10);
            if (parts[i].empty() || end == parts[i].c_str() ||
                *end != '\0' || value < 0 || value > 255)
                return false;
            channels[i] = static_cast<unsigned int>(value);
        }
        out = attrdata::Color{static_cast<std::uint8_t>(channels[0]),
                              static_cast<std::uint8_t>(channels[1]),
                              static_cast<std::uint8_t>(channels[2]),
                              static_cast<std::uint8_t>(channels[3])};
    } else if (kind == "beam") {
        std::array<double, 6> values{};
        if (!doubles(6, values.data())) return false;
        out = attrdata::Beam{values[0], values[1], values[2],
                             values[3], values[4], values[5]};
    } else if (kind == "depth") {
        std::array<double, 3> values{};
        if (!doubles(3, values.data())) return false;
        out = attrdata::Depth{values[0], values[1], values[2]};
    } else {
        return false;
    }
    return true;
}
int attrdataRoleCode(const std::string& role) {
    if (role == "apply") return 1;
    if (role == "already") return 2;
    if (role == "missing-live") return 3;
    if (role == "missing-slot") return 4;
    if (role == "unsupported") return 5;
    return 0;
}
bool attrdataValidToken(const std::string& token) {
    if (token.empty() || token.size() > 64) return false;
    for (const char c : token) {
        const bool ok = (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
    }
    return true;
}
}  // namespace

namespace {
bool attrdataCanonicalize(AttrdataProfile& profile) {
    profile.name = progdataTrim(profile.name);
    if (!progdataValidName(profile.name, 128)) return false;
    {
        auto attributes = profile.registry.all();
        if (attributes.size() > 256) return false;
        attrdata::Registry rebuilt;
        for (auto& attribute : attributes) {
            if (!attrdataCanonicalAttribute(attribute) ||
                rebuilt.find(attribute.id) != nullptr ||
                !rebuilt.set(attribute))
                return false;
        }
        profile.registry = std::move(rebuilt);
    }
    {
        const auto colors = profile.colors.search();
        if (colors.size() > 256) return false;
        attrdata::ColorRegistry rebuilt;
        for (auto color : colors) {
            color.name = progdataTrim(color.name);
            if (!progdataValidName(color.name, 128) ||
                !rebuilt.add(color.name, color.value))
                return false;
        }
        profile.colors = std::move(rebuilt);
    }
    return attrdataCanonicalCatalog(profile.presets) &&
           attrdataCanonicalCatalog(profile.templates);
}
std::string attrdataSnapshotEncode(const AttrdataProfile& profile) {
    std::string out =
        "LUMEN-ATTRDATA-UI/1\nP\t" + attrdataEsc(profile.name) + "\n";
    auto attrLine = [&out](char tag, const attrdata::Attribute& a) {
        out.push_back(tag);
        out += "\t" + attrdataEsc(a.id) + "\t" + attrdataEsc(a.label) +
               "\t" + attrdataEsc(a.unit) + "\t" +
               std::string(attrdata::kind_name(
                   attrdata::kind_of(a.value))) +
               "\t" + attrdataValueCsv(a.value) + "\n";
    };
    for (const auto& attribute : profile.registry.all())
        attrLine('A', attribute);
    for (const auto& color : profile.colors.search())
        out += "C\t" + attrdataEsc(color.name) + "\t" +
               attrdataValueCsv(attrdata::Value{color.value}) + "\n";
    auto catalog = [&out, &attrLine](char tag,
                                     const attrdata::Catalog& cat) {
        for (const auto& preset : cat.all()) {
            out.push_back(tag);
            out += "\t" + attrdataEsc(preset.id) + "\t" +
                   attrdataEsc(preset.name) + "\n";
            for (const auto& attribute : preset.attributes)
                attrLine('a', attribute);
        }
    };
    catalog('S', profile.presets);
    catalog('T', profile.templates);
    return out;
}
bool attrdataSnapshotDecode(const std::string& text,
                            AttrdataProfile& out) {
    if (text.empty() || text.size() > 1024 * 1024) return false;
    AttrdataProfile candidate;
    candidate.name.clear();
    bool header = false, profileSeen = false, inPreset = false;
    attrdata::Catalog* currentCatalog = nullptr;
    attrdata::Preset current;
    auto flush = [&]() {
        if (!inPreset) return true;
        inPreset = false;
        if (currentCatalog->find(current.id) != nullptr) return false;
        return currentCatalog->save(current);
    };
    std::size_t pos = 0;
    std::size_t records = 0;
    while (pos < text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string line = end == std::string::npos
                               ? text.substr(pos)
                               : text.substr(pos, end - pos);
        pos = end == std::string::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || ++records > 8192) return false;
        if (!header) {
            if (line != "LUMEN-ATTRDATA-UI/1") return false;
            header = true;
            continue;
        }
        const auto fields = attrdataSplit(line, '\t');
        auto parseAttribute = [&](attrdata::Attribute& attribute) {
            if (fields.size() != 6) return false;
            attrdata::Value value;
            if (!attrdataUnesc(fields[1], attribute.id) ||
                !attrdataUnesc(fields[2], attribute.label) ||
                !attrdataUnesc(fields[3], attribute.unit) ||
                !attrdataParseValue(fields[4], fields[5], value))
                return false;
            attribute.value = value;
            return attrdata::valid(attribute);
        };
        if (fields[0] == "P" && fields.size() == 2 && !profileSeen &&
            records == 2) {
            if (!attrdataUnesc(fields[1], candidate.name)) return false;
            profileSeen = true;
        } else if (fields[0] == "A" && profileSeen && !inPreset) {
            attrdata::Attribute attribute;
            if (!parseAttribute(attribute) ||
                candidate.registry.find(attribute.id) != nullptr ||
                !candidate.registry.set(attribute))
                return false;
        } else if (fields[0] == "C" && fields.size() == 3 && profileSeen &&
                   !inPreset) {
            std::string name;
            attrdata::Value value;
            if (!attrdataUnesc(fields[1], name) ||
                !attrdataParseValue("color", fields[2], value) ||
                !candidate.colors.add(name,
                                      std::get<attrdata::Color>(value)))
                return false;
        } else if ((fields[0] == "S" || fields[0] == "T") &&
                   fields.size() == 3 && profileSeen) {
            if (!flush()) return false;
            currentCatalog =
                fields[0] == "S" ? &candidate.presets : &candidate.templates;
            current = attrdata::Preset{};
            if (!attrdataUnesc(fields[1], current.id) ||
                !attrdataUnesc(fields[2], current.name))
                return false;
            inPreset = true;
        } else if (fields[0] == "a" && inPreset) {
            attrdata::Attribute attribute;
            if (!parseAttribute(attribute)) return false;
            current.attributes.push_back(attribute);
        } else {
            return false;
        }
    }
    if (!header || !profileSeen || !flush() ||
        !attrdataCanonicalize(candidate))
        return false;
    out = std::move(candidate);
    return true;
}
}  // namespace

bool ShowEngine::commitAttrdataProfile(AttrdataProfile candidate) {
    if (!attrdataCanonicalize(candidate)) return false;
    if (attrdataSnapshotEncode(attrdataProfile_) ==
        attrdataSnapshotEncode(candidate))
        return true;  // identical no-op
    attrdataUndo_.push_back(attrdataProfile_);
    if (attrdataUndo_.size() > 32) attrdataUndo_.erase(attrdataUndo_.begin());
    attrdataRedo_.clear();
    attrdataProfile_ = std::move(candidate);
    if (attrdataCaptured_) attrdataHasPreview_ = false;  // invalidate
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
void ShowEngine::clearAttrdataSession() {
    attrdataCaptured_ = false;
    attrdataHasPreview_ = false;
    attrdataSelection_.clear();
    attrdataEntries_.clear();
}
bool ShowEngine::attrdataSetAttribute(
    const attrdata::Attribute& attribute) {
    AttrdataProfile candidate = attrdataProfile_;
    attrdata::Attribute item = attribute;
    item.id = progdataTrim(item.id);
    item.label = progdataTrim(item.label);
    item.unit = progdataTrim(item.unit);
    if (!candidate.registry.set(item)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataRemoveAttribute(const std::string& id) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.registry.erase(progdataTrim(id))) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataClearAttributes() {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.registry.replace({})) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataAddColor(const std::string& name,
                                  const attrdata::Color& color) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.colors.add(progdataTrim(name), color)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataReplaceColor(const std::string& name,
                                      const attrdata::Color& color) {
    const std::string key = progdataTrim(name);
    if (!attrdataProfile_.colors.find(key)) return false;
    AttrdataProfile candidate = attrdataProfile_;
    candidate.colors.erase(key);
    if (!candidate.colors.add(key, color)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataRemoveColor(const std::string& name) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.colors.erase(progdataTrim(name))) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataApplyColorToStored(
    const std::string& name, const std::string& attributeId) {
    const std::string colorName = progdataTrim(name);
    const std::string id = progdataTrim(attributeId);
    const attrdata::Color* color = attrdataProfile_.colors.find(colorName);
    if (color == nullptr || id.empty()) return false;
    AttrdataProfile candidate = attrdataProfile_;
    attrdata::Attribute attribute{id, colorName, "", *color};
    if (const attrdata::Attribute* existing =
            candidate.registry.find(id)) {
        attribute.label = existing->label;
        attribute.unit = existing->unit;
    }
    if (!candidate.registry.set(attribute)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
namespace {
bool attrdataCapturePreset(const AttrdataProfile& profile,
                           const std::string& id, const std::string& name,
                           const std::vector<std::string>& attributeIds,
                           attrdata::Preset& out) {
    if (attributeIds.empty() || attributeIds.size() > 64) return false;
    attrdata::Preset preset{progdataTrim(id), progdataTrim(name), {}};
    std::map<std::string, bool> seen;
    for (const std::string& rawId : attributeIds) {
        const std::string attributeId = progdataTrim(rawId);
        if (attributeId.empty() ||
            !seen.emplace(attributeId, true).second)
            return false;
        const attrdata::Attribute* attribute =
            profile.registry.find(attributeId);
        if (attribute == nullptr) return false;
        preset.attributes.push_back(*attribute);
    }
    out = std::move(preset);
    return true;
}
}  // namespace
bool ShowEngine::attrdataSavePreset(
    const std::string& id, const std::string& name,
    const std::vector<std::string>& attributeIds) {
    if (attrdataProfile_.presets.find(progdataTrim(id))) return false;
    attrdata::Preset preset;
    if (!attrdataCapturePreset(attrdataProfile_, id, name, attributeIds,
                               preset))
        return false;
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.presets.save(preset)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataReplacePreset(
    const std::string& id, const std::string& name,
    const std::vector<std::string>& attributeIds) {
    if (!attrdataProfile_.presets.find(progdataTrim(id))) return false;
    attrdata::Preset preset;
    if (!attrdataCapturePreset(attrdataProfile_, id, name, attributeIds,
                               preset))
        return false;
    AttrdataProfile candidate = attrdataProfile_;
    candidate.presets.erase(preset.id);
    if (!candidate.presets.save(preset)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataRemovePreset(const std::string& id) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.presets.erase(progdataTrim(id))) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataApplyPresetToStored(const std::string& id) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.presets.apply(progdataTrim(id), candidate.registry))
        return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataSaveTemplate(
    const std::string& id, const std::string& name,
    const std::vector<std::string>& attributeIds) {
    if (attrdataProfile_.templates.find(progdataTrim(id))) return false;
    attrdata::Preset preset;
    if (!attrdataCapturePreset(attrdataProfile_, id, name, attributeIds,
                               preset))
        return false;
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.templates.save(preset)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataReplaceTemplate(
    const std::string& id, const std::string& name,
    const std::vector<std::string>& attributeIds) {
    if (!attrdataProfile_.templates.find(progdataTrim(id))) return false;
    attrdata::Preset preset;
    if (!attrdataCapturePreset(attrdataProfile_, id, name, attributeIds,
                               preset))
        return false;
    AttrdataProfile candidate = attrdataProfile_;
    candidate.templates.erase(preset.id);
    if (!candidate.templates.save(preset)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataRemoveTemplate(const std::string& id) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.templates.erase(progdataTrim(id))) return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataApplyTemplateToStored(const std::string& id) {
    AttrdataProfile candidate = attrdataProfile_;
    if (!candidate.templates.apply(progdataTrim(id), candidate.registry))
        return false;
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataSetProfileName(const std::string& name) {
    AttrdataProfile candidate = attrdataProfile_;
    candidate.name = progdataTrim(name);
    return commitAttrdataProfile(std::move(candidate));
}
bool ShowEngine::attrdataImportProfile(const std::string& encoded) {
    if (encoded.size() > 1024 * 1024) return false;
    attrdata::Profile decoded;
    if (!attrdata::decode_profile(encoded, decoded)) return false;
    AttrdataProfile candidate = attrdataProfile_;
    candidate.name = decoded.name;
    if (!candidate.registry.replace(decoded.attributes)) return false;
    return commitAttrdataProfile(std::move(candidate));
}
std::string ShowEngine::attrdataExportProfile() const {
    std::string encoded;
    return attrdata::export_profile(attrdataProfile_.registry,
                                    attrdataProfile_.name, encoded)
               ? encoded
               : std::string();
}
bool ShowEngine::attrdataSearchAttributes(const std::string& text,
                                          int kindIdx, int sortIdx,
                                          bool descending) {
    if (text.size() > 128 || kindIdx < -1 || kindIdx > 3 ||
        sortIdx < 0 || sortIdx > 2)
        return false;
    attrdataAttrQuery_ = progdataTrim(text);
    attrdataKindIdx_ = kindIdx;
    attrdataSortIdx_ = sortIdx;
    attrdataAttrDesc_ = descending;
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataSearchColors(const std::string& text,
                                      bool descending) {
    if (text.size() > 128) return false;
    attrdataColorQuery_ = progdataTrim(text);
    attrdataColorDesc_ = descending;
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataSearchPresets(const std::string& text,
                                       bool descending) {
    if (text.size() > 128) return false;
    attrdataPresetQuery_ = progdataTrim(text);
    attrdataPresetDesc_ = descending;
    bump(ChangeDomain::Attrdata);
    return true;
}
AttrdataEntry ShowEngine::attrdataEntryComputed(
    const AttrdataEntry& stored) const {
    AttrdataEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.changed = attrdataHasPreview_ && e.writable && e.active &&
                !alignFanSameState(true, e.previewValue, e.basePresent,
                                   e.baseValue);
    e.stale = attrdataHasPreview_ &&
              (e.active != e.baseActive ||
               !alignFanSameState(e.livePresent, e.liveValue,
                                  e.basePresent, e.baseValue));
    return e;
}
void ShowEngine::refreshAttrdataFlat() {
    attrdataFlatPresent_.assign(slots_.size(), 0);
    attrdataFlatBasePresent_.assign(slots_.size(), 0);
    attrdataFlatBaseValues_.assign(slots_.size(), 0.0);
    attrdataFlatPreviewPresent_.assign(slots_.size(), 0);
    attrdataFlatPreviewValues_.assign(slots_.size(), 0.0);
    attrdataFlatChanged_.assign(slots_.size(), 0);
    attrdataFlatStale_.assign(slots_.size(), 0);
    attrdataFlatIndex_.assign(slots_.size(), -1);
    attrdataFlatRole_.assign(slots_.size(), 0);
    if (!attrdataCaptured_) return;
    for (auto& stored : attrdataEntries_) {
        const AttrdataEntry e = attrdataEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;  // missing-slot: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        attrdataFlatPresent_[si] = 1;
        attrdataFlatIndex_[si] = e.index;
        attrdataFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        attrdataFlatBaseValues_[si] = e.baseValue;
        attrdataFlatPreviewPresent_[si] =
            attrdataHasPreview_ && e.writable ? 1 : 0;
        attrdataFlatPreviewValues_[si] = e.previewValue;
        attrdataFlatChanged_[si] = e.changed ? 1 : 0;
        attrdataFlatStale_[si] = e.stale ? 1 : 0;
        attrdataFlatRole_[si] =
            attrdataHasPreview_ ? attrdataRoleCode(e.role) : 0;
    }
}
namespace {
struct AttrdataComponent {
    std::string component;
    std::string attribute;
    std::string storedText;
    bool writable = false;
    double preview = 0.0;
};
std::vector<AttrdataComponent> attrdataExpand(
    const attrdata::Attribute& attribute) {
    std::vector<AttrdataComponent> out;
    if (const auto* scalar = std::get_if<double>(&attribute.value)) {
        AttrdataComponent c;
        c.attribute = upper(attribute.id);
        c.storedText = attrdataValueText(attribute);
        if (attrdataValidToken(c.attribute) && attribute.unit == "%" &&
            *scalar >= 0.0 && *scalar <= 100.0) {
            c.writable = true;
            c.preview = *scalar / 100.0;
        } else if (attrdataValidToken(c.attribute) &&
                   (attribute.unit.empty() || attribute.unit == "01") &&
                   *scalar >= 0.0 && *scalar <= 1.0) {
            c.writable = true;
            c.preview = *scalar;
        }
        out.push_back(c);
    } else if (const auto* color =
                   std::get_if<attrdata::Color>(&attribute.value)) {
        const std::array<std::pair<const char*, std::uint8_t>, 4> parts{{
            {"red", color->r}, {"green", color->g},
            {"blue", color->b}, {"white", color->w}}};
        for (const auto& [name, channel] : parts) {
            AttrdataComponent c;
            c.component = name;
            c.attribute = upper(name);
            c.storedText = std::to_string(channel);
            c.writable = true;
            c.preview = channel / 255.0;
            out.push_back(c);
        }
    } else if (const auto* beam =
                   std::get_if<attrdata::Beam>(&attribute.value)) {
        const std::array<std::tuple<const char*, double, bool>, 6> parts{{
            {"pan", beam->pan, true}, {"tilt", beam->tilt, true},
            {"zoom", beam->zoom, false}, {"focus", beam->focus, false},
            {"iris", beam->iris, false}, {"shutter", beam->shutter, false}}};
        for (const auto& [name, value, signedRange] : parts) {
            AttrdataComponent c;
            c.component = name;
            c.attribute = upper(name);
            c.storedText = attrdataNumShort(value);
            if (attribute.unit == "%" && signedRange && value >= -100.0 &&
                value <= 100.0) {
                c.writable = true;
                c.preview = (value + 100.0) / 200.0;
            } else if (attribute.unit == "%" && !signedRange &&
                       value >= 0.0 && value <= 100.0) {
                c.writable = true;
                c.preview = value / 100.0;
            }
            out.push_back(c);
        }
    } else {
        AttrdataComponent c;
        c.component = "depth";
        c.attribute = upper(attribute.id);
        c.storedText = attrdataValueText(attribute);
        out.push_back(c);
    }
    return out;
}
}  // namespace
bool ShowEngine::buildAttrdataEntries(
    const std::vector<int>& selection,
    std::vector<AttrdataEntry>& out) const {
    if (selection.empty() || selection.size() > 512 ||
        attrdataProfile_.registry.size() == 0)
        return false;
    std::map<int, bool> seenFixtures;
    for (const int fixtureId : selection) {
        if (fixtureId <= 0 || fixtureId > 100000 ||
            !seenFixtures.emplace(fixtureId, true).second)
            return false;
    }
    const auto attributes = attrdataProfile_.registry.all();
    std::vector<AttrdataEntry> entries;
    std::map<std::pair<int, std::string>, std::string> identities;
    for (std::size_t index = 0; index < selection.size(); ++index) {
        const int fixtureId = selection[index];
        for (const auto& attribute : attributes) {
            for (const auto& component : attrdataExpand(attribute)) {
                const auto identity =
                    std::make_pair(fixtureId, component.attribute);
                if (!identities.emplace(identity, attribute.id).second)
                    return false;  // ambiguous programmer identity
                if (entries.size() >= 8192) return false;
                AttrdataEntry e;
                e.fixtureId = fixtureId;
                e.index = static_cast<int>(index);
                e.sourceId = attribute.id;
                e.kind = std::string(attrdata::kind_name(
                    attrdata::kind_of(attribute.value)));
                e.component = component.component;
                e.attribute = component.attribute;
                e.storedText = component.storedText;
                e.writable = component.writable;
                const auto live =
                    programmerValue(fixtureId, e.attribute);
                e.basePresent = live.has_value();
                e.baseValue = live.value_or(0.0);
                e.baseActive = slotIndex(fixtureId, e.attribute) >= 0;
                e.active = e.baseActive;
                e.previewPresent = component.writable;
                e.previewValue = component.preview;
                if (!e.writable)
                    e.role = "unsupported";
                else if (!e.active)
                    e.role = "missing-slot";
                else if (!e.basePresent)
                    e.role = "missing-live";
                else if (std::abs(e.baseValue - e.previewValue) <= 1e-9)
                    e.role = "already";
                else
                    e.role = "apply";
                entries.push_back(e);
            }
        }
    }
    out = std::move(entries);
    return true;
}
void ShowEngine::pushAttrdataSessionUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    AttrdataSnapshot snap;
    snap.captured = attrdataCaptured_;
    snap.hasPreview = attrdataHasPreview_;
    snap.selection = attrdataSelection_;
    snap.entries = attrdataEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    attrdataSessionUndo_.push_back(std::move(snap));
    if (attrdataSessionUndo_.size() > 32)
        attrdataSessionUndo_.erase(attrdataSessionUndo_.begin());
    attrdataSessionRedo_.clear();
}
void ShowEngine::restoreAttrdataSnapshot(const AttrdataSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
        if (cloneCaptured_) {
            refreshCloneFlat(); bump(ChangeDomain::Clone);
        }
        if (progdataCaptured_) {
            refreshProgdataFlat(); bump(ChangeDomain::Progdata);
        }
        if (paldataCaptured_) {
            refreshPaldataFlat(); bump(ChangeDomain::Paldata);
        }
    }
    attrdataCaptured_ = snap.captured;
    attrdataHasPreview_ = snap.hasPreview;
    attrdataSelection_ = snap.selection;
    attrdataEntries_ = snap.entries;
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
}
bool ShowEngine::attrdataCapture(const std::vector<int>& selection) {
    for (const int fixtureId : selection)
        if (fixtureIndex(fixtureId) < 0) return false;
    std::vector<AttrdataEntry> entries;
    if (!buildAttrdataEntries(selection, entries)) return false;
    pushAttrdataSessionUndo();
    attrdataCaptured_ = true;
    attrdataHasPreview_ = true;
    attrdataSelection_ = selection;
    attrdataEntries_ = std::move(entries);
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataPreview() {
    if (!attrdataCaptured_) return false;
    std::vector<AttrdataEntry> entries;
    if (!buildAttrdataEntries(attrdataSelection_, entries)) return false;
    pushAttrdataSessionUndo();
    attrdataEntries_ = std::move(entries);
    attrdataHasPreview_ = true;
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataClearPreview() {
    if (!attrdataCaptured_ || !attrdataHasPreview_) return false;
    pushAttrdataSessionUndo();
    attrdataHasPreview_ = false;
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataApply() {
    if (!attrdataCaptured_ || !attrdataHasPreview_) return false;
    const AttrdataState st = attrdataState();
    if (st.staleCount > 0) return false;  // atomic stale guard, all rows
    if (st.changedCount == 0) return true;  // clean no-op
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const AttrdataEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute}, e.previewValue});
        }
    pushAttrdataSessionUndo(affected, guard);
    // Transactional write (validated above; identity writes cannot
    // fail): programmer pri 40, changed writable rows only.
    // Missing-slot/unsupported rows are never written; the stored
    // profile is untouched by the live transfer.
    for (const AttrdataEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId, e.attribute,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
    if (cloneCaptured_) { refreshCloneFlat(); bump(ChangeDomain::Clone); }
    if (progdataCaptured_) {
        refreshProgdataFlat(); bump(ChangeDomain::Progdata);
    }
    if (paldataCaptured_) {
        refreshPaldataFlat(); bump(ChangeDomain::Paldata);
    }
    // Rebase: base = applied live; preview kept, changed == 0.
    for (AttrdataEntry& e : attrdataEntries_) {
        const auto v = programmerValue(e.fixtureId, e.attribute);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
        e.baseActive = slotIndex(e.fixtureId, e.attribute) >= 0;
        if (e.role == "apply" || e.role == "missing-live")
            e.role = "already";
    }
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataDiscard() {
    if (!attrdataCaptured_) return false;
    pushAttrdataSessionUndo();
    clearAttrdataSession();
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataSessionUndo() {
    if (attrdataSessionUndo_.empty()) return false;
    AttrdataSnapshot snap = attrdataSessionUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;  // history unchanged, no clobber
    }
    attrdataSessionUndo_.pop_back();
    AttrdataSnapshot current;
    current.captured = attrdataCaptured_;
    current.hasPreview = attrdataHasPreview_;
    current.selection = attrdataSelection_;
    current.entries = attrdataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    attrdataSessionRedo_.push_back(std::move(current));
    if (attrdataSessionRedo_.size() > 32)
        attrdataSessionRedo_.erase(attrdataSessionRedo_.begin());
    restoreAttrdataSnapshot(snap);
    return true;
}
bool ShowEngine::attrdataSessionRedo() {
    if (attrdataSessionRedo_.empty()) return false;
    AttrdataSnapshot snap = attrdataSessionRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    attrdataSessionRedo_.pop_back();
    AttrdataSnapshot current;
    current.captured = attrdataCaptured_;
    current.hasPreview = attrdataHasPreview_;
    current.selection = attrdataSelection_;
    current.entries = attrdataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    attrdataSessionUndo_.push_back(std::move(current));
    if (attrdataSessionUndo_.size() > 32)
        attrdataSessionUndo_.erase(attrdataSessionUndo_.begin());
    restoreAttrdataSnapshot(snap);
    return true;
}
bool ShowEngine::attrdataUndo() {
    if (attrdataUndo_.empty()) return false;
    attrdataRedo_.push_back(attrdataProfile_);
    if (attrdataRedo_.size() > 32) attrdataRedo_.erase(attrdataRedo_.begin());
    attrdataProfile_ = attrdataUndo_.back();
    attrdataUndo_.pop_back();
    if (attrdataCaptured_) attrdataHasPreview_ = false;
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
bool ShowEngine::attrdataRedo() {
    if (attrdataRedo_.empty()) return false;
    attrdataUndo_.push_back(attrdataProfile_);
    if (attrdataUndo_.size() > 32) attrdataUndo_.erase(attrdataUndo_.begin());
    attrdataProfile_ = attrdataRedo_.back();
    attrdataRedo_.pop_back();
    if (attrdataCaptured_) attrdataHasPreview_ = false;
    refreshAttrdataFlat();
    bump(ChangeDomain::Attrdata);
    return true;
}
AttrdataState ShowEngine::attrdataState() const {
    AttrdataState st;
    st.captured = attrdataCaptured_;
    st.hasPreview = attrdataCaptured_ && attrdataHasPreview_;
    st.profile = attrdataProfile_;
    st.selection = attrdataSelection_;
    st.canUndo = !attrdataUndo_.empty();
    st.canRedo = !attrdataRedo_.empty();
    st.canSessionUndo = !attrdataSessionUndo_.empty();
    st.canSessionRedo = !attrdataSessionRedo_.empty();
    if (!attrdataCaptured_) return st;
    st.entries.reserve(attrdataEntries_.size());
    for (const AttrdataEntry& stored : attrdataEntries_) {
        AttrdataEntry e = attrdataEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "missing-live") ++st.missingLiveCount;
            if (e.role == "missing-slot") ++st.missingSlotCount;
            if (e.role == "unsupported") ++st.unsupportedCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::attrdataStateJson() const {
    const AttrdataState st = attrdataState();
    attrdata::SearchQuery query;
    query.text = attrdataAttrQuery_;
    if (attrdataKindIdx_ >= 0)
        query.kind = static_cast<attrdata::Kind>(attrdataKindIdx_);
    query.sort = static_cast<attrdata::SortKey>(attrdataSortIdx_);
    query.descending = attrdataAttrDesc_;
    const auto attributes = attrdataProfile_.registry.search(query);
    const auto colors = attrdataProfile_.colors.search(
        attrdataColorQuery_, attrdataColorDesc_);
    const auto presets = attrdataProfile_.presets.search(
        attrdataPresetQuery_, attrdataPresetDesc_);
    const auto templates = attrdataProfile_.templates.search(
        attrdataPresetQuery_, attrdataPresetDesc_);
    const std::string exported = attrdataExportProfile();
    attrdata::Profile roundtrip;
    const bool codecOk =
        !exported.empty() &&
        attrdata::decode_profile(exported, roundtrip) &&
        roundtrip.name == attrdataProfile_.name &&
        roundtrip.attributes == attrdataProfile_.registry.all();
    std::string out = "{\"engine\":true,\"priority\":40";
    out += ",\"profileName\":\"" + jsonEscape(attrdataProfile_.name) + "\"";
    out += ",\"attributeCount\":" +
           std::to_string(attrdataProfile_.registry.size());
    out += ",\"shownAttributes\":" + std::to_string(attributes.size());
    out += ",\"colorCount\":" +
           std::to_string(attrdataProfile_.colors.search().size());
    out += ",\"shownColors\":" + std::to_string(colors.size());
    out += ",\"presetCount\":" +
           std::to_string(attrdataProfile_.presets.all().size());
    out += ",\"templateCount\":" +
           std::to_string(attrdataProfile_.templates.all().size());
    out += ",\"profileBytes\":" + std::to_string(exported.size());
    out += ",\"snapshotBytes\":" +
           std::to_string(attrdataSnapshotEncode(attrdataProfile_).size());
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"txOff\":true";
    out += ",\"profileExport\":\"" + jsonEscape(exported) + "\"";
    out += ",\"attributes\":[";
    bool first = true;
    for (const auto& attribute : attributes) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(attribute.id) + "\"";
        out += ",\"label\":\"" + jsonEscape(attribute.label) + "\"";
        out += ",\"unit\":\"" + jsonEscape(attribute.unit) + "\"";
        out += ",\"kind\":\"" +
               std::string(attrdata::kind_name(
                   attrdata::kind_of(attribute.value))) +
               "\"";
        out += ",\"valueText\":\"" +
               jsonEscape(attrdataValueText(attribute)) + "\"";
        out += ",\"valueCsv\":\"" +
               jsonEscape(attrdataValueCsv(attribute.value)) + "\"";
        if (const auto* color =
                std::get_if<attrdata::Color>(&attribute.value))
            out += ",\"hex\":\"" + attrdataHexColor(*color) + "\"";
        out += "}";
    }
    out += "],\"colors\":[";
    first = true;
    for (const auto& color : colors) {
        if (!first) out += ",";
        first = false;
        out += "{\"name\":\"" + jsonEscape(color.name) + "\"";
        out += ",\"r\":" + std::to_string(color.value.r);
        out += ",\"g\":" + std::to_string(color.value.g);
        out += ",\"b\":" + std::to_string(color.value.b);
        out += ",\"w\":" + std::to_string(color.value.w);
        out += ",\"hex\":\"" + attrdataHexColor(color.value) + "\"}";
    }
    auto catalogJson = [&out](const char* key,
                              const std::vector<attrdata::Preset>& items) {
        out += ",\"";
        out += key;
        out += "\":[";
        bool firstItem = true;
        for (const auto& preset : items) {
            if (!firstItem) out += ",";
            firstItem = false;
            std::string ids, text;
            for (const auto& attribute : preset.attributes) {
                if (!ids.empty()) { ids += ","; text += " · "; }
                ids += attribute.id;
                text += attribute.id + "=" + attrdataValueText(attribute);
            }
            out += "{\"id\":\"" + jsonEscape(preset.id) + "\"";
            out += ",\"name\":\"" + jsonEscape(preset.name) + "\"";
            out += ",\"count\":" +
                   std::to_string(preset.attributes.size());
            out += ",\"idsCsv\":\"" + jsonEscape(ids) + "\"";
            out += ",\"attrsText\":\"" + jsonEscape(text) + "\"}";
        }
        out += "]";
    };
    out += "]";
    catalogJson("presets", presets);
    catalogJson("templates", templates);
    out += ",\"captured\":" + std::string(st.captured ? "true" : "false");
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"selection\":[";
    for (std::size_t i = 0; i < st.selection.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.selection[i]);
    out += "]";
    out += ",\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"missingLive\":" + std::to_string(st.missingLiveCount);
    out += ",\"missingSlot\":" + std::to_string(st.missingSlotCount);
    out += ",\"unsupported\":" + std::to_string(st.unsupportedCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"persisted\":true,\"sessionPersisted\":false,\"rows\":[";
    first = true;
    for (const AttrdataEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"source\":\"" + jsonEscape(e.sourceId) + "\"";
        out += ",\"kind\":\"" + jsonEscape(e.kind) + "\"";
        out += ",\"component\":\"" + jsonEscape(e.component) + "\"";
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"stored\":\"" + jsonEscape(e.storedText) + "\"";
        out += ",\"writable\":" +
               std::string(e.writable ? "true" : "false");
        out += ",\"live\":" +
               (e.livePresent ? num(e.liveValue) : std::string("null"));
        out += ",\"base\":" +
               (e.basePresent ? num(e.baseValue) : std::string("null"));
        out += ",\"preview\":" +
               (st.hasPreview && e.writable ? num(e.previewValue)
                                            : std::string("null"));
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":\"" +
               jsonEscape(st.hasPreview ? e.role : std::string()) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::attrdataPreviewValue(
    int fixtureId, const std::string& attribute) const {
    if (!attrdataCaptured_ || !attrdataHasPreview_) return std::nullopt;
    const std::string attr = upper(attribute);
    for (const AttrdataEntry& e : attrdataEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr && e.writable)
            return e.previewValue;
    return std::nullopt;
}


// ---------------------------------------------------------------- paldata
namespace {
bool paldataTrimPalette(paldata::Palette& palette) {
    palette.id = progdataTrim(palette.id);
    palette.name = progdataTrim(palette.name);
    palette.note = progdataTrim(palette.note);
    for (std::string& tag : palette.tags) tag = progdataTrim(tag);
    return progdataValidName(palette.name, 128) &&
           paldata::validate(palette);
}
bool paldataValidFilter(paldata::Filter& filter) {
    filter.text = progdataTrim(filter.text);
    if (filter.text.size() > 128 || !progdataValidUtf8(filter.text) ||
        filter.tags.size() > 32)
        return false;
    for (const unsigned char c : filter.text)
        if (c < 0x20 || c == 0x7f) return false;
    for (std::string& tag : filter.tags) {
        tag = progdataTrim(tag);
        if (!progdataValidName(tag, 32)) return false;
    }
    const int sort = static_cast<int>(filter.sort_by);
    return sort >= 0 && sort <= 4;
}
std::string paldataSlug(const std::string& name) {
    std::string slug;
    for (const char raw : name) {
        const auto c = static_cast<unsigned char>(raw);
        if (c >= 'A' && c <= 'Z')
            slug += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '-' || c == '_' || c == '.')
            slug += raw;
        else if (!slug.empty() && slug.back() != '-')
            slug += '-';
        if (slug.size() >= 48) break;
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    return slug.empty() ? std::string("template") : slug;
}
bool paldataCanonicalize(PaldataProfile& profile) {
    profile.name = progdataTrim(profile.name);
    if (!progdataValidName(profile.name, 128)) return false;
    if (profile.registry.size() > 256 ||
        profile.templates.size() > 128 ||
        profile.savedSearches.size() > 64 ||
        profile.teach.rejected_signatures.size() > 256 ||
        profile.teach.accepted > 1000000000u ||
        profile.teach.rejected > 1000000000u ||
        profile.teach.edited > 1000000000u)
        return false;
    paldata::Registry registry;
    for (paldata::Palette palette : profile.registry.all()) {
        if (!paldataTrimPalette(palette) ||
            !registry.insert(std::move(palette)))
            return false;
    }
    profile.registry = std::move(registry);
    paldata::TemplateRegistry templates;
    for (paldata::Template item : profile.templates.templates()) {
        item.name = progdataTrim(item.name);
        if (!progdataValidName(item.name, 64) ||
            !paldataTrimPalette(item.palette) ||
            !templates.add(std::move(item)))
            return false;
    }
    profile.templates = std::move(templates);
    std::map<std::string, paldata::Filter> searches;
    for (const auto& entry : profile.savedSearches) {
        const std::string name = progdataTrim(entry.first);
        paldata::Filter filter = entry.second;
        if (!progdataValidName(name, 64) || !paldataValidFilter(filter) ||
            !searches.emplace(name, filter).second)
            return false;
    }
    profile.savedSearches = std::move(searches);
    for (const std::string& sig : profile.teach.rejected_signatures) {
        if (sig.empty() || sig.size() > 4096) return false;
        for (const char c : sig) {
            const bool ok = (c >= '0' && c <= '9') ||
                            (c >= 'A' && c <= 'F') || c == ';';
            if (!ok) return false;
        }
    }
    return true;
}
std::string paldataEscList(const std::vector<std::string>& items) {
    if (items.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += ",";
        out += attrdataEsc(items[i]);
    }
    return out;
}
bool paldataUnescList(const std::string& text,
                      std::vector<std::string>& out) {
    out.clear();
    if (text == "-") return true;
    if (text.empty()) return false;
    for (const std::string& item : attrdataSplit(text, ',')) {
        std::string value;
        if (!attrdataUnesc(item, value)) return false;
        out.push_back(value);
    }
    return true;
}
std::string paldataSnapshotEncode(const PaldataProfile& profile) {
    const auto palettes = profile.registry.export_data();
    std::vector<paldata::Palette> prototypes;
    for (const paldata::Template& item : profile.templates.templates())
        prototypes.push_back(item.palette);
    const auto templates = paldata::export_palettes(prototypes);
    const std::string pal = palettes ? *palettes : std::string();
    const std::string tpl = templates ? *templates : std::string();
    std::string out = "LUMEN-PALDATA-UI/1\nP\t" +
                      attrdataEsc(profile.name) + "\n";
    out += "palettes " + std::to_string(pal.size()) + "\n" + pal;
    out += "templates " + std::to_string(tpl.size()) + "\n" + tpl;
    for (const paldata::Template& item : profile.templates.templates())
        out += "T\t" + attrdataEsc(item.name) + "\n";
    out += "teach\t" + std::to_string(profile.teach.accepted) + "\t" +
           std::to_string(profile.teach.rejected) + "\t" +
           std::to_string(profile.teach.edited) + "\t" +
           paldataEscList(profile.teach.rejected_signatures) + "\n";
    for (const auto& [name, filter] : profile.savedSearches) {
        out += "saved-search\t" + attrdataEsc(name) + "\t" +
               attrdataEsc(filter.text) + "\t" +
               paldataEscList(filter.tags) + "\t" +
               std::to_string(static_cast<int>(filter.sort_by)) + "\t" +
               (filter.descending ? "1" : "0") + "\t" +
               (filter.favorites_only ? "1" : "0") + "\t" +
               (filter.locked_only ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
bool paldataParseCount(const std::string& text, std::size_t& out) {
    if (text.empty() || text.size() > 10) return false;
    std::size_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + static_cast<std::size_t>(c - '0');
    }
    out = value;
    return true;
}
bool paldataSnapshotDecode(const std::string& text,
                           PaldataProfile& out) {
    if (text.size() > 1024 * 1024) return false;
    const std::string header = "LUMEN-PALDATA-UI/1\n";
    if (text.rfind(header, 0) != 0) return false;
    std::size_t pos = header.size();
    auto readLine = [&](std::string& line) {
        const std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) return false;
        line = text.substr(pos, eol - pos);
        pos = eol + 1;
        return true;
    };
    PaldataProfile candidate;
    std::string line;
    if (!readLine(line)) return false;
    {
        const auto fields = attrdataSplit(line, '\t');
        if (fields.size() != 2 || fields[0] != "P" ||
            !attrdataUnesc(fields[1], candidate.name))
            return false;
    }
    auto readSection = [&](const char* label, std::string& payload) {
        std::string head;
        if (!readLine(head)) return false;
        const std::string prefix = std::string(label) + " ";
        if (head.rfind(prefix, 0) != 0) return false;
        std::size_t len = 0;
        if (!paldataParseCount(head.substr(prefix.size()), len) ||
            pos + len > text.size())
            return false;
        payload = text.substr(pos, len);
        pos += len;
        return true;
    };
    std::string pal, tpl;
    if (!readSection("palettes", pal) ||
        !readSection("templates", tpl))
        return false;
    if (!candidate.registry.import_data(pal)) return false;
    auto prototypes = paldata::import_palettes(tpl);
    if (!prototypes) return false;
    std::vector<std::string> templateNames;
    bool haveTeach = false, haveEnd = false;
    while (pos < text.size()) {
        if (!readLine(line)) return false;
        if (line == "end") {
            haveEnd = pos == text.size();
            break;
        }
        const auto fields = attrdataSplit(line, '\t');
        if (fields.empty()) return false;
        if (fields[0] == "T" && fields.size() == 2 && !haveTeach) {
            std::string name;
            if (!attrdataUnesc(fields[1], name)) return false;
            templateNames.push_back(name);
        } else if (fields[0] == "teach" && fields.size() == 5 &&
                   !haveTeach) {
            haveTeach = true;
            if (!paldataParseCount(fields[1],
                                   candidate.teach.accepted) ||
                !paldataParseCount(fields[2],
                                   candidate.teach.rejected) ||
                !paldataParseCount(fields[3], candidate.teach.edited) ||
                !paldataUnescList(
                    fields[4], candidate.teach.rejected_signatures))
                return false;
        } else if (fields[0] == "saved-search" &&
                   fields.size() == 8 && haveTeach) {
            std::string name;
            paldata::Filter filter;
            std::size_t sort = 0;
            if (!attrdataUnesc(fields[1], name) ||
                !attrdataUnesc(fields[2], filter.text) ||
                !paldataUnescList(fields[3], filter.tags) ||
                !paldataParseCount(fields[4], sort) || sort > 4 ||
                (fields[5] != "0" && fields[5] != "1") ||
                (fields[6] != "0" && fields[6] != "1") ||
                (fields[7] != "0" && fields[7] != "1"))
                return false;
            filter.sort_by = static_cast<paldata::SortBy>(sort);
            filter.descending = fields[5] == "1";
            filter.favorites_only = fields[6] == "1";
            filter.locked_only = fields[7] == "1";
            if (!candidate.savedSearches.emplace(name, filter).second)
                return false;
        } else {
            return false;
        }
    }
    if (!haveTeach || !haveEnd ||
        templateNames.size() != prototypes->size())
        return false;
    for (std::size_t i = 0; i < prototypes->size(); ++i)
        if (!candidate.templates.add(
                paldata::Template{templateNames[i], (*prototypes)[i]}))
            return false;
    if (!paldataCanonicalize(candidate)) return false;
    out = std::move(candidate);
    return true;
}
int paldataRoleCode(const std::string& role) {
    if (role == "apply") return 1;
    if (role == "already") return 2;
    if (role == "missing-live") return 3;
    if (role == "missing-slot") return 4;
    return 0;
}
double paldataSrgbToLinear(double v) {
    return v <= 0.04045 ? v / 12.92
                        : std::pow((v + 0.055) / 1.055, 2.4);
}
double paldataLinearToSrgb(double v) {
    return v <= 0.0031308 ? v * 12.92
                          : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}
// Declared sampling (see PaldataEntry): premultiplied RGBA bytes.
std::uint32_t paldataSample(const paldata::Palette& palette, double t) {
    if (palette.profile.cyclic && t >= 1.0) t = 0.0;
    const double pos = t * 10000.0;
    const auto& stops = palette.stops;
    std::size_t hi = 1;
    while (hi + 1 < stops.size() &&
           static_cast<double>(stops[hi].position) < pos)
        ++hi;
    if (pos <= 0.0) hi = 1;
    const paldata::Stop& a = stops[hi - 1];
    const paldata::Stop& b = stops[hi];
    double frac = 0.0;
    if (palette.profile.interpolation == paldata::Interpolation::Step &&
        pos >= static_cast<double>(b.position))
        frac = 1.0;  // exact stop boundary takes that stop
    if (palette.profile.interpolation == paldata::Interpolation::Linear &&
        b.position > a.position)
        frac = std::clamp((pos - a.position) /
                              static_cast<double>(b.position - a.position),
                          0.0, 1.0);
    auto channel = [&](int shift, bool alpha) {
        const double va =
            static_cast<double>((a.rgba >> shift) & 0xFFu) / 255.0;
        const double vb =
            static_cast<double>((b.rgba >> shift) & 0xFFu) / 255.0;
        double v;
        if (!alpha &&
            palette.profile.color_space == paldata::ColorSpace::Linear)
            v = paldataLinearToSrgb(paldataSrgbToLinear(va) +
                                    (paldataSrgbToLinear(vb) -
                                     paldataSrgbToLinear(va)) * frac);
        else
            v = va + (vb - va) * frac;
        return std::clamp(v, 0.0, 1.0);
    };
    const double alpha = channel(0, true);
    auto byte = [&](int shift) {
        return static_cast<std::uint32_t>(std::lround(
            channel(shift, false) * alpha * 255.0));
    };
    return (byte(24) << 24u) | (byte(16) << 16u) | (byte(8) << 8u) |
           static_cast<std::uint32_t>(std::lround(alpha * 255.0));
}
std::string paldataHexRgba(std::uint32_t rgba) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%08X", rgba);
    return buf;
}
std::string paldataPaletteJson(const paldata::Palette& palette) {
    std::string out = "{\"id\":\"" + jsonEscape(palette.id) +
                      "\",\"name\":\"" + jsonEscape(palette.name) +
                      "\",\"tags\":[";
    for (std::size_t i = 0; i < palette.tags.size(); ++i)
        out += (i ? ",\"" : "\"") + jsonEscape(palette.tags[i]) + "\"";
    out += "],\"stops\":[";
    for (std::size_t i = 0; i < palette.stops.size(); ++i) {
        if (i) out += ",";
        out += "{\"pos\":" + std::to_string(palette.stops[i].position) +
               ",\"rgba\":\"" + paldataHexRgba(palette.stops[i].rgba) +
               "\"}";
    }
    const auto code = paldata::encode_profile(palette.profile);
    out += "],\"stopCount\":" + std::to_string(palette.stops.size()) +
           ",\"interpolation\":" +
           std::to_string(
               static_cast<int>(palette.profile.interpolation)) +
           ",\"colorSpace\":" +
           std::to_string(static_cast<int>(palette.profile.color_space)) +
           ",\"cyclic\":" + (palette.profile.cyclic ? "true" : "false") +
           ",\"locked\":" + (palette.locked ? "true" : "false") +
           ",\"favorite\":" + (palette.favorite ? "true" : "false") +
           ",\"note\":\"" + jsonEscape(palette.note) + "\"" +
           ",\"profileCode\":\"" + (code ? *code : std::string()) +
           "\"}";
    return out;
}
}  // namespace

bool ShowEngine::commitPaldataProfile(PaldataProfile candidate) {
    if (!paldataCanonicalize(candidate)) return false;
    if (paldataSnapshotEncode(paldataProfile_) ==
        paldataSnapshotEncode(candidate))
        return true;  // identical no-op
    paldataUndo_.push_back(paldataProfile_);
    if (paldataUndo_.size() > 32) paldataUndo_.erase(paldataUndo_.begin());
    paldataRedo_.clear();
    paldataProfile_ = std::move(candidate);
    if (paldataCaptured_) paldataHasPreview_ = false;  // invalidate
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
void ShowEngine::clearPaldataSession() {
    paldataCaptured_ = false;
    paldataHasPreview_ = false;
    paldataSelection_.clear();
    paldataPaletteId_.clear();
    paldataOffset_ = 0.0;
    paldataSpread_ = 1.0;
    paldataReverse_ = false;
    paldataEntries_.clear();
}
bool ShowEngine::paldataAddPalette(const paldata::Palette& palette) {
    PaldataProfile candidate = paldataProfile_;
    paldata::Palette item = palette;
    if (!paldataTrimPalette(item) ||
        !candidate.registry.insert(std::move(item)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataReplacePalette(const paldata::Palette& palette) {
    PaldataProfile candidate = paldataProfile_;
    paldata::Palette item = palette;
    if (!paldataTrimPalette(item) ||
        !candidate.registry.replace(std::move(item)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataRemovePalette(const std::string& id) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.erase(progdataTrim(id))) return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataInstantiatePreset(const std::string& key,
                                          const std::string& newId) {
    auto palette = paldata::instantiate_preset(progdataTrim(key),
                                               progdataTrim(newId));
    if (!palette) return false;
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.insert(std::move(*palette))) return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataSetLocked(const std::string& id, bool value) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.set_locked(progdataTrim(id), value))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataSetFavorite(const std::string& id, bool value) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.set_favorite(progdataTrim(id), value))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataSetNote(const std::string& id,
                                const std::string& note) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.set_note(progdataTrim(id),
                                     progdataTrim(note)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataMovePalette(const std::string& id, int newIndex) {
    if (newIndex < 0) return false;
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.move(
            progdataTrim(id), static_cast<std::size_t>(newIndex)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataRenamePalette(const std::string& id,
                                      const std::string& newId) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.registry.rename_id(progdataTrim(id),
                                      progdataTrim(newId)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataDuplicatePalette(const std::string& id,
                                         const std::string& newId) {
    PaldataProfile candidate = paldataProfile_;
    auto copy = candidate.registry.duplicate(progdataTrim(id),
                                             progdataTrim(newId));
    if (!copy || !candidate.registry.insert(std::move(*copy)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataAddTemplate(const std::string& name,
                                    const std::string& paletteId) {
    const std::string tplName = progdataTrim(name);
    auto source = paldataProfile_.registry.get(progdataTrim(paletteId));
    if (!source || !progdataValidName(tplName, 64)) return false;
    paldata::Palette prototype = *source;
    prototype.name = tplName;
    prototype.id = paldataSlug(tplName);
    const std::string base = prototype.id;
    int suffix = 2;
    while (true) {
        bool clash = false;
        for (const paldata::Template& item :
             paldataProfile_.templates.templates())
            if (item.palette.id == prototype.id) clash = true;
        if (!clash) break;
        prototype.id = base + "-" + std::to_string(suffix++);
        if (prototype.id.size() > 64) return false;
    }
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.templates.add(
            paldata::Template{tplName, std::move(prototype)}))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataInstantiateTemplate(const std::string& name,
                                            const std::string& newId) {
    PaldataProfile candidate = paldataProfile_;
    auto palette = candidate.templates.instantiate(
        progdataTrim(name), progdataTrim(newId));
    if (!palette || !candidate.registry.insert(std::move(*palette)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataRemoveTemplate(const std::string& name) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.templates.erase(progdataTrim(name))) return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataRenameTemplate(const std::string& name,
                                       const std::string& newName) {
    PaldataProfile candidate = paldataProfile_;
    if (!candidate.templates.rename(progdataTrim(name),
                                    progdataTrim(newName)))
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataBatch(const std::vector<std::string>& ids,
                              const std::string& op,
                              const std::string& valueText,
                              int valueInt) {
    if (ids.size() > 512) return false;
    std::vector<std::string> trimmed;
    for (const std::string& id : ids) trimmed.push_back(progdataTrim(id));
    PaldataProfile candidate = paldataProfile_;
    paldataBatch_ = candidate.registry.batch(
        trimmed, progdataTrim(op), valueText, valueInt);
    if (!paldataBatch_.valid) {
        bump(ChangeDomain::Paldata);
        return false;
    }
    const bool ok = commitPaldataProfile(std::move(candidate));
    if (ok) bump(ChangeDomain::Paldata);  // batch result is state too
    return ok;
}
bool ShowEngine::paldataReport(int format) {
    auto report = paldataProfile_.registry.report(format);
    if (!report) return false;
    paldataReportText_ = std::move(*report);
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataImportData(const std::string& encoded,
                                   int policy) {
    if (encoded.size() > 1024 * 1024 || policy < 0 || policy > 3)
        return false;
    PaldataProfile candidate = paldataProfile_;
    const bool ok = candidate.registry.import_data_policy(
        encoded, static_cast<paldata::ImportPolicy>(policy),
        &paldataImportResult_);
    if (!ok) {
        bump(ChangeDomain::Paldata);
        return false;
    }
    const bool committed = commitPaldataProfile(std::move(candidate));
    if (committed) bump(ChangeDomain::Paldata);
    return committed;
}
std::string ShowEngine::paldataExportData() const {
    const auto encoded = paldataProfile_.registry.export_data();
    return encoded ? *encoded : std::string();
}
bool ShowEngine::paldataSetProfileName(const std::string& name) {
    PaldataProfile candidate = paldataProfile_;
    candidate.name = progdataTrim(name);
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataSearch(const std::string& text,
                               const std::vector<std::string>& tags,
                               int sortIdx, bool descending,
                               bool favoritesOnly, bool lockedOnly) {
    if (sortIdx < 0 || sortIdx > 4) return false;
    paldata::Filter filter{text, tags,
                           static_cast<paldata::SortBy>(sortIdx),
                           descending, favoritesOnly, lockedOnly};
    if (!paldataValidFilter(filter)) return false;
    paldataFilter_ = std::move(filter);
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataSaveSearch(const std::string& name) {
    PaldataProfile candidate = paldataProfile_;
    candidate.savedSearches[progdataTrim(name)] = paldataFilter_;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataApplySavedSearch(const std::string& name) {
    const auto found =
        paldataProfile_.savedSearches.find(progdataTrim(name));
    if (found == paldataProfile_.savedSearches.end()) return false;
    paldataFilter_ = found->second;
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataDeleteSavedSearch(const std::string& name) {
    PaldataProfile candidate = paldataProfile_;
    if (candidate.savedSearches.erase(progdataTrim(name)) == 0)
        return false;
    return commitPaldataProfile(std::move(candidate));
}
bool ShowEngine::paldataPropose(const std::string& mood,
                                const std::vector<std::string>& tags,
                                int stopCount, bool cyclic,
                                int interpolation) {
    if (interpolation < 0 || interpolation > 1 || tags.size() > 32)
        return false;
    paldata::PaletteRequest request;
    request.mood = progdataTrim(mood);
    if (request.mood.size() > 64) return false;
    for (const std::string& tag : tags) {
        request.tags.push_back(progdataTrim(tag));
        if (!progdataValidName(request.tags.back(), 32)) return false;
    }
    request.stop_count = stopCount;
    request.cyclic = cyclic;
    request.interpolation =
        static_cast<paldata::Interpolation>(interpolation);
    paldataProposal_ = paldata::propose_palette(
        paldataProfile_.registry, request, paldataProfile_.teach);
    paldataPreviewText_.clear();
    bump(ChangeDomain::Paldata);
    return paldataProposal_.valid;
}
bool ShowEngine::paldataPreviewProposal(const std::string& paletteId) {
    if (!paldataProposal_.valid) return false;
    paldata::Palette candidate = paldataProposal_.palette;
    const std::string id = progdataTrim(paletteId);
    if (!id.empty()) candidate.id = id;
    if (!paldata::validate(candidate)) return false;
    paldataPreviewText_ =
        paldata::preview_palette(paldataProfile_.registry, candidate) +
        " · " + paldataProposal_.explain;
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataApplyProposal(const std::string& paletteId) {
    if (!paldataProposal_.valid) return false;
    paldata::Palette candidate = paldataProposal_.palette;
    const std::string id = progdataTrim(paletteId);
    if (!id.empty()) candidate.id = id;
    if (!paldataAddPalette(candidate)) return false;
    paldataPreviewText_ =
        "apply: palette " + candidate.id +
        " inserita nel profilo motore (annullabile), nessuna "
        "fixture pilotata finche' non la applichi in sessione, "
        "uscita bloccata, TX OFF";
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataTeach(int mode) {
    if (mode < 0 || mode > 2) return false;
    PaldataProfile candidate = paldataProfile_;
    if (mode == 0) {
        ++candidate.teach.accepted;
    } else if (mode == 1) {
        ++candidate.teach.rejected;
        if (paldataProposal_.valid) {
            candidate.teach.rejected_signatures.push_back(
                paldata::palette_signature(paldataProposal_.palette));
            while (candidate.teach.rejected_signatures.size() > 256)
                candidate.teach.rejected_signatures.erase(
                    candidate.teach.rejected_signatures.begin());
        }
    } else {
        ++candidate.teach.edited;
    }
    return commitPaldataProfile(std::move(candidate));
}
PaldataEntry ShowEngine::paldataEntryComputed(
    const PaldataEntry& stored) const {
    PaldataEntry e = stored;
    e.active = slotIndex(e.fixtureId, e.attribute) >= 0;
    const auto live = programmerValue(e.fixtureId, e.attribute);
    e.livePresent = live.has_value();
    e.liveValue = live.value_or(0.0);
    e.changed = paldataHasPreview_ && e.active &&
                !alignFanSameState(true, e.previewValue, e.basePresent,
                                   e.baseValue);
    e.stale = paldataHasPreview_ &&
              (e.active != e.baseActive ||
               !alignFanSameState(e.livePresent, e.liveValue,
                                  e.basePresent, e.baseValue));
    return e;
}
void ShowEngine::refreshPaldataFlat() {
    paldataFlatPresent_.assign(slots_.size(), 0);
    paldataFlatBasePresent_.assign(slots_.size(), 0);
    paldataFlatBaseValues_.assign(slots_.size(), 0.0);
    paldataFlatPositions_.assign(slots_.size(), 0.0);
    paldataFlatPreviewPresent_.assign(slots_.size(), 0);
    paldataFlatPreviewValues_.assign(slots_.size(), 0.0);
    paldataFlatChanged_.assign(slots_.size(), 0);
    paldataFlatStale_.assign(slots_.size(), 0);
    paldataFlatIndex_.assign(slots_.size(), -1);
    paldataFlatRole_.assign(slots_.size(), 0);
    if (!paldataCaptured_) return;
    for (auto& stored : paldataEntries_) {
        const PaldataEntry e = paldataEntryComputed(stored);
        stored.active = e.active;
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot < 0) continue;  // missing-slot: counted, no flat row
        const std::size_t si = static_cast<std::size_t>(slot);
        paldataFlatPresent_[si] = 1;
        paldataFlatIndex_[si] = e.index;
        paldataFlatPositions_[si] = e.position;
        paldataFlatBasePresent_[si] = e.basePresent ? 1 : 0;
        paldataFlatBaseValues_[si] = e.baseValue;
        paldataFlatPreviewPresent_[si] = paldataHasPreview_ ? 1 : 0;
        paldataFlatPreviewValues_[si] = e.previewValue;
        paldataFlatChanged_[si] = e.changed ? 1 : 0;
        paldataFlatStale_[si] = e.stale ? 1 : 0;
        paldataFlatRole_[si] =
            paldataHasPreview_ ? paldataRoleCode(e.role) : 0;
    }
}
bool ShowEngine::buildPaldataEntries(
    const std::vector<int>& selection, const std::string& paletteId,
    double offset, double spread, bool reverse,
    std::vector<PaldataEntry>& out) const {
    if (selection.empty() || selection.size() > 512 ||
        !std::isfinite(offset) || !std::isfinite(spread) ||
        offset < 0.0 || offset > 1.0 || spread < 0.0 || spread > 1.0 ||
        offset + spread > 1.0 + 1e-9)
        return false;
    const auto palette =
        paldataProfile_.registry.get(progdataTrim(paletteId));
    if (!palette) return false;
    std::map<int, bool> seen;
    for (const int fixtureId : selection) {
        if (fixtureId <= 0 || fixtureId > 100000 ||
            !seen.emplace(fixtureId, true).second)
            return false;
    }
    std::vector<PaldataEntry> entries;
    const std::array<std::pair<const char*, const char*>, 3> parts{{
        {"red", "RED"}, {"green", "GREEN"}, {"blue", "BLUE"}}};
    for (std::size_t index = 0; index < selection.size(); ++index) {
        double frac = selection.size() == 1
                          ? 0.0
                          : static_cast<double>(index) /
                                static_cast<double>(selection.size() - 1);
        if (reverse) frac = 1.0 - frac;
        const double t = std::clamp(offset + spread * frac, 0.0, 1.0);
        const std::uint32_t rgba = paldataSample(*palette, t);
        for (std::size_t c = 0; c < parts.size(); ++c) {
            PaldataEntry e;
            e.fixtureId = selection[index];
            e.index = static_cast<int>(index);
            e.paletteId = palette->id;
            e.component = parts[c].first;
            e.attribute = parts[c].second;
            e.position = t;
            e.rgba = rgba;
            char tbuf[32];
            std::snprintf(tbuf, sizeof(tbuf), "%.3f", t);
            e.storedText = paldataHexRgba(rgba) + " @ " + tbuf;
            const auto live = programmerValue(e.fixtureId, e.attribute);
            e.basePresent = live.has_value();
            e.baseValue = live.value_or(0.0);
            e.baseActive = slotIndex(e.fixtureId, e.attribute) >= 0;
            e.active = e.baseActive;
            e.previewPresent = true;
            e.previewValue =
                static_cast<double>(
                    (rgba >> (24u - 8u * static_cast<unsigned>(c))) &
                    0xFFu) /
                255.0;
            if (!e.active)
                e.role = "missing-slot";
            else if (!e.basePresent)
                e.role = "missing-live";
            else if (std::abs(e.baseValue - e.previewValue) <= 1e-9)
                e.role = "already";
            else
                e.role = "apply";
            entries.push_back(std::move(e));
        }
    }
    out = std::move(entries);
    return true;
}
void ShowEngine::pushPaldataSessionUndo(
    const std::vector<std::pair<int, std::string>>& progAffected,
    const std::vector<std::pair<std::pair<int, std::string>,
                                std::optional<double>>>& progGuard) {
    PaldataSnapshot snap;
    snap.captured = paldataCaptured_;
    snap.hasPreview = paldataHasPreview_;
    snap.selection = paldataSelection_;
    snap.paletteId = paldataPaletteId_;
    snap.offset = paldataOffset_;
    snap.spread = paldataSpread_;
    snap.reverse = paldataReverse_;
    snap.entries = paldataEntries_;
    for (const auto& key : progAffected)
        snap.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
    snap.programmerGuard = progGuard;
    paldataSessionUndo_.push_back(std::move(snap));
    if (paldataSessionUndo_.size() > 32)
        paldataSessionUndo_.erase(paldataSessionUndo_.begin());
    paldataSessionRedo_.clear();
}
void ShowEngine::restorePaldataSnapshot(const PaldataSnapshot& snap) {
    for (const auto& [key, value] : snap.programmerRestore) {
        if (value)
            project_.console.programmer.setAttribute(key.first, key.second,
                                                     *value);
        else
            project_.console.programmer.releaseAttribute(key.first,
                                                         key.second);
        const int slot = slotIndex(key.first, key.second);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = value ? 1 : 0;
            if (value) programmerValues_[si] = clamp01(*value);
        }
    }
    if (!snap.programmerRestore.empty()) {
        bump(ChangeDomain::Programmer);
        if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
        if (alignFanCaptured_) {
            refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
        }
        if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
        if (cloneCaptured_) {
            refreshCloneFlat(); bump(ChangeDomain::Clone);
        }
        if (progdataCaptured_) {
            refreshProgdataFlat(); bump(ChangeDomain::Progdata);
        }
        if (attrdataCaptured_) {
            refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
        }
    }
    paldataCaptured_ = snap.captured;
    paldataHasPreview_ = snap.hasPreview;
    paldataSelection_ = snap.selection;
    paldataPaletteId_ = snap.paletteId;
    paldataOffset_ = snap.offset;
    paldataSpread_ = snap.spread;
    paldataReverse_ = snap.reverse;
    paldataEntries_ = snap.entries;
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
}
bool ShowEngine::paldataCapture(const std::vector<int>& selection,
                                const std::string& paletteId,
                                double offset, double spread,
                                bool reverse) {
    for (const int fixtureId : selection)
        if (fixtureIndex(fixtureId) < 0) return false;
    std::vector<PaldataEntry> entries;
    if (!buildPaldataEntries(selection, paletteId, offset, spread,
                             reverse, entries))
        return false;
    pushPaldataSessionUndo();
    paldataCaptured_ = true;
    paldataHasPreview_ = true;
    paldataSelection_ = selection;
    paldataPaletteId_ = progdataTrim(paletteId);
    paldataOffset_ = offset;
    paldataSpread_ = spread;
    paldataReverse_ = reverse;
    paldataEntries_ = std::move(entries);
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataPreview() {
    if (!paldataCaptured_) return false;
    std::vector<PaldataEntry> entries;
    if (!buildPaldataEntries(paldataSelection_, paldataPaletteId_,
                             paldataOffset_, paldataSpread_,
                             paldataReverse_, entries))
        return false;
    pushPaldataSessionUndo();
    paldataEntries_ = std::move(entries);
    paldataHasPreview_ = true;
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataClearPreview() {
    if (!paldataCaptured_ || !paldataHasPreview_) return false;
    pushPaldataSessionUndo();
    paldataHasPreview_ = false;
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataApply() {
    if (!paldataCaptured_ || !paldataHasPreview_) return false;
    const PaldataState st = paldataState();
    if (st.staleCount > 0) return false;  // atomic stale guard, all rows
    if (st.changedCount == 0) return true;  // clean no-op
    std::vector<std::pair<int, std::string>> affected;
    std::vector<std::pair<std::pair<int, std::string>,
                          std::optional<double>>> guard;
    for (const PaldataEntry& e : st.entries)
        if (e.changed) {
            affected.push_back({e.fixtureId, e.attribute});
            guard.push_back({{e.fixtureId, e.attribute}, e.previewValue});
        }
    pushPaldataSessionUndo(affected, guard);
    // Transactional write (validated above): programmer pri 40,
    // changed rows only. Missing-slot rows are never written; the
    // stored profile is untouched by the live transfer.
    for (const PaldataEntry& e : st.entries) {
        if (!e.changed) continue;
        project_.console.programmer.setAttribute(e.fixtureId, e.attribute,
                                                 e.previewValue);
        const int slot = slotIndex(e.fixtureId, e.attribute);
        if (slot >= 0) {
            const std::size_t si = static_cast<std::size_t>(slot);
            programmerPresent_[si] = 1;
            programmerValues_[si] = e.previewValue;
        }
    }
    bump(ChangeDomain::Programmer);
    if (blindCaptured_) { refreshBlindFlat(); bump(ChangeDomain::Blind); }
    if (alignFanCaptured_) {
        refreshAlignFanFlat(); bump(ChangeDomain::AlignFan);
    }
    if (homeCaptured_) { refreshHomeFlat(); bump(ChangeDomain::Home); }
    if (cloneCaptured_) { refreshCloneFlat(); bump(ChangeDomain::Clone); }
    if (progdataCaptured_) {
        refreshProgdataFlat(); bump(ChangeDomain::Progdata);
    }
    if (attrdataCaptured_) {
        refreshAttrdataFlat(); bump(ChangeDomain::Attrdata);
    }
    // Rebase: base = applied live; preview kept, changed == 0.
    for (PaldataEntry& e : paldataEntries_) {
        const auto v = programmerValue(e.fixtureId, e.attribute);
        e.basePresent = v.has_value();
        e.baseValue = v.value_or(0.0);
        e.baseActive = slotIndex(e.fixtureId, e.attribute) >= 0;
        if (e.role == "apply" || e.role == "missing-live")
            e.role = "already";
    }
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataDiscard() {
    if (!paldataCaptured_) return false;
    pushPaldataSessionUndo();
    clearPaldataSession();
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataSessionUndo() {
    if (paldataSessionUndo_.empty()) return false;
    PaldataSnapshot snap = paldataSessionUndo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;  // history unchanged, no clobber
    }
    paldataSessionUndo_.pop_back();
    PaldataSnapshot current;
    current.captured = paldataCaptured_;
    current.hasPreview = paldataHasPreview_;
    current.selection = paldataSelection_;
    current.paletteId = paldataPaletteId_;
    current.offset = paldataOffset_;
    current.spread = paldataSpread_;
    current.reverse = paldataReverse_;
    current.entries = paldataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    paldataSessionRedo_.push_back(std::move(current));
    if (paldataSessionRedo_.size() > 32)
        paldataSessionRedo_.erase(paldataSessionRedo_.begin());
    restorePaldataSnapshot(snap);
    return true;
}
bool ShowEngine::paldataSessionRedo() {
    if (paldataSessionRedo_.empty()) return false;
    PaldataSnapshot snap = paldataSessionRedo_.back();
    for (const auto& [key, expected] : snap.programmerGuard) {
        const auto current = programmerValue(key.first, key.second);
        if (!alignFanSameState(current.has_value(),
                               current.value_or(0.0),
                               expected.has_value(),
                               expected.value_or(0.0)))
            return false;
    }
    paldataSessionRedo_.pop_back();
    PaldataSnapshot current;
    current.captured = paldataCaptured_;
    current.hasPreview = paldataHasPreview_;
    current.selection = paldataSelection_;
    current.paletteId = paldataPaletteId_;
    current.offset = paldataOffset_;
    current.spread = paldataSpread_;
    current.reverse = paldataReverse_;
    current.entries = paldataEntries_;
    for (const auto& [key, value] : snap.programmerRestore) {
        current.programmerRestore.push_back(
            {key, programmerValue(key.first, key.second)});
        current.programmerGuard.push_back({key, value});
    }
    paldataSessionUndo_.push_back(std::move(current));
    if (paldataSessionUndo_.size() > 32)
        paldataSessionUndo_.erase(paldataSessionUndo_.begin());
    restorePaldataSnapshot(snap);
    return true;
}
bool ShowEngine::paldataUndo() {
    if (paldataUndo_.empty()) return false;
    paldataRedo_.push_back(paldataProfile_);
    if (paldataRedo_.size() > 32) paldataRedo_.erase(paldataRedo_.begin());
    paldataProfile_ = paldataUndo_.back();
    paldataUndo_.pop_back();
    if (paldataCaptured_) paldataHasPreview_ = false;
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
bool ShowEngine::paldataRedo() {
    if (paldataRedo_.empty()) return false;
    paldataUndo_.push_back(paldataProfile_);
    if (paldataUndo_.size() > 32) paldataUndo_.erase(paldataUndo_.begin());
    paldataProfile_ = paldataRedo_.back();
    paldataRedo_.pop_back();
    if (paldataCaptured_) paldataHasPreview_ = false;
    refreshPaldataFlat();
    bump(ChangeDomain::Paldata);
    return true;
}
PaldataState ShowEngine::paldataState() const {
    PaldataState st;
    st.captured = paldataCaptured_;
    st.hasPreview = paldataCaptured_ && paldataHasPreview_;
    st.profile = paldataProfile_;
    st.selection = paldataSelection_;
    st.paletteId = paldataPaletteId_;
    st.offset = paldataOffset_;
    st.spread = paldataSpread_;
    st.reverse = paldataReverse_;
    st.canUndo = !paldataUndo_.empty();
    st.canRedo = !paldataRedo_.empty();
    st.canSessionUndo = !paldataSessionUndo_.empty();
    st.canSessionRedo = !paldataSessionRedo_.empty();
    st.batch = paldataBatch_;
    st.importResult = paldataImportResult_;
    st.proposal = paldataProposal_;
    st.previewText = paldataPreviewText_;
    st.reportText = paldataReportText_;
    if (!paldataCaptured_) return st;
    st.entries.reserve(paldataEntries_.size());
    for (const PaldataEntry& stored : paldataEntries_) {
        PaldataEntry e = paldataEntryComputed(stored);
        if (e.active) ++st.activeCount; else ++st.inactive;
        if (st.hasPreview) {
            if (e.changed) ++st.changedCount;
            if (e.role == "already") ++st.alreadyCount;
            if (e.role == "missing-live") ++st.missingLiveCount;
            if (e.role == "missing-slot") ++st.missingSlotCount;
            if (e.stale) ++st.staleCount;
        }
        st.entries.push_back(std::move(e));
    }
    st.canApply = st.hasPreview && st.staleCount == 0 &&
                  st.changedCount > 0;
    return st;
}
std::string ShowEngine::paldataStateJson() const {
    const PaldataState st = paldataState();
    const auto all = st.profile.registry.all();
    const auto shown = st.profile.registry.search(paldataFilter_);
    const auto stats = st.profile.registry.stats();
    const std::string snapshot = paldataSnapshotEncode(st.profile);
    PaldataProfile restored;
    const bool codecOk = paldataSnapshotDecode(snapshot, restored) &&
                         paldataSnapshotEncode(restored) == snapshot;
    auto optNum = [](bool present, double v) {
        return present ? num(v) : std::string("null");
    };
    std::string out = "{\"profileName\":\"" +
        jsonEscape(st.profile.name) +
        "\",\"engineOwned\":true,\"demoSeed\":false"
        ",\"physicalOutputEnabled\":false,\"priority\":40";
    out += ",\"paletteCount\":" + std::to_string(all.size());
    out += ",\"shownPalettes\":" + std::to_string(shown.size());
    out += ",\"stopCount\":" + std::to_string(stats.stops);
    out += ",\"lockedCount\":" + std::to_string(stats.locked);
    out += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    out += ",\"issueCount\":" + std::to_string(stats.issue_count);
    out += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    out += ",\"exportBytes\":" + std::to_string(paldataExportData().size());
    out += ",\"codecOk\":" + std::string(codecOk ? "true" : "false");
    out += ",\"diagnostics\":[";
    for (std::size_t i = 0; i < stats.diagnostics.size(); ++i)
        out += (i ? ",\"" : "\"") + jsonEscape(stats.diagnostics[i]) + "\"";
    out += "],\"registryOrder\":[";
    const auto order = st.profile.registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i)
        out += (i ? ",\"" : "\"") + jsonEscape(order[i]) + "\"";
    out += "],\"palettes\":[";
    for (std::size_t i = 0; i < shown.size(); ++i)
        out += (i ? "," : "") + paldataPaletteJson(shown[i]);
    out += "],\"presets\":[";
    const auto presets = paldata::built_in_presets();
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i) out += ",";
        out += "{\"key\":\"" + jsonEscape(presets[i].key) +
               "\",\"title\":\"" + jsonEscape(presets[i].title) +
               "\",\"palette\":" + paldataPaletteJson(presets[i].palette) +
               "}";
    }
    out += "],\"templates\":[";
    const auto templates = st.profile.templates.templates();
    for (std::size_t i = 0; i < templates.size(); ++i) {
        if (i) out += ",";
        out += "{\"name\":\"" + jsonEscape(templates[i].name) +
               "\",\"palette\":" + paldataPaletteJson(templates[i].palette) +
               "}";
    }
    out += "],\"batch\":{\"valid\":" +
           std::string(st.batch.valid ? "true" : "false") +
           ",\"changed\":" + std::to_string(st.batch.changed) +
           ",\"locked\":" + std::to_string(st.batch.locked) +
           ",\"missing\":" + std::to_string(st.batch.missing) +
           ",\"skipped\":" + std::to_string(st.batch.skipped) + "}";
    out += ",\"importResult\":{\"valid\":" +
           std::string(st.importResult.valid ? "true" : "false") +
           ",\"added\":" + std::to_string(st.importResult.added) +
           ",\"replaced\":" + std::to_string(st.importResult.replaced) +
           ",\"renamed\":" + std::to_string(st.importResult.renamed) +
           ",\"skipped\":" + std::to_string(st.importResult.skipped) + "}";
    out += ",\"proposal\":{\"valid\":" +
           std::string(st.proposal.valid ? "true" : "false");
    if (st.proposal.valid) {
        out += ",\"score\":" + std::to_string(st.proposal.score) +
               ",\"rationale\":\"" + jsonEscape(st.proposal.rationale) +
               "\",\"explain\":\"" + jsonEscape(st.proposal.explain) +
               "\",\"palette\":" + paldataPaletteJson(st.proposal.palette);
    }
    out += "}";
    out += ",\"previewText\":\"" + jsonEscape(st.previewText) + "\"";
    out += ",\"reportText\":\"" + jsonEscape(st.reportText) + "\"";
    out += ",\"teachAccepted\":" +
           std::to_string(st.profile.teach.accepted);
    out += ",\"teachRejected\":" +
           std::to_string(st.profile.teach.rejected);
    out += ",\"teachEdited\":" + std::to_string(st.profile.teach.edited);
    out += ",\"savedSearches\":[";
    bool firstSaved = true;
    for (const auto& [name, filter] : st.profile.savedSearches) {
        (void)filter;
        out += (firstSaved ? "\"" : ",\"") + jsonEscape(name) + "\"";
        firstSaved = false;
    }
    out += "],\"captured\":" +
           std::string(st.captured ? "true" : "false");
    out += ",\"hasPreview\":" +
           std::string(st.hasPreview ? "true" : "false");
    out += ",\"paletteId\":\"" + jsonEscape(st.paletteId) + "\"";
    out += ",\"offset\":" + num(st.offset);
    out += ",\"spread\":" + num(st.spread);
    out += ",\"reverse\":" + std::string(st.reverse ? "true" : "false");
    out += ",\"selection\":[";
    for (std::size_t i = 0; i < st.selection.size(); ++i)
        out += (i ? "," : "") + std::to_string(st.selection[i]);
    out += "],\"count\":" + std::to_string(st.entries.size());
    out += ",\"active\":" + std::to_string(st.activeCount);
    out += ",\"inactive\":" + std::to_string(st.inactive);
    out += ",\"changed\":" + std::to_string(st.changedCount);
    out += ",\"already\":" + std::to_string(st.alreadyCount);
    out += ",\"missingLive\":" + std::to_string(st.missingLiveCount);
    out += ",\"missingSlot\":" + std::to_string(st.missingSlotCount);
    out += ",\"stale\":" + std::to_string(st.staleCount);
    out += ",\"canApply\":" + std::string(st.canApply ? "true" : "false");
    out += ",\"canUndo\":" + std::string(st.canUndo ? "true" : "false");
    out += ",\"canRedo\":" + std::string(st.canRedo ? "true" : "false");
    out += ",\"canSessionUndo\":" +
           std::string(st.canSessionUndo ? "true" : "false");
    out += ",\"canSessionRedo\":" +
           std::string(st.canSessionRedo ? "true" : "false");
    out += ",\"profilePersisted\":true,\"sessionPersisted\":false";
    out += ",\"rows\":[";
    bool first = true;
    for (const PaldataEntry& e : st.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(e.fixtureId);
        out += ",\"index\":" + std::to_string(e.index);
        out += ",\"paletteId\":\"" + jsonEscape(e.paletteId) + "\"";
        out += ",\"component\":\"" + jsonEscape(e.component) + "\"";
        out += ",\"attribute\":\"" + jsonEscape(e.attribute) + "\"";
        out += ",\"position\":" + num(e.position);
        out += ",\"rgba\":\"" + paldataHexRgba(e.rgba) + "\"";
        out += ",\"stored\":\"" + jsonEscape(e.storedText) + "\"";
        out += ",\"live\":" + optNum(e.livePresent, e.liveValue);
        out += ",\"base\":" + optNum(e.basePresent, e.baseValue);
        out += ",\"preview\":" +
               optNum(st.hasPreview && e.previewPresent, e.previewValue);
        out += ",\"changed\":" +
               std::string(e.changed ? "true" : "false");
        out += ",\"stale\":" + std::string(e.stale ? "true" : "false");
        out += ",\"role\":\"" +
               jsonEscape(st.hasPreview ? e.role : std::string()) + "\"";
        out += ",\"active\":" + std::string(e.active ? "true" : "false");
        out += "}";
    }
    out += "]}";
    return out;
}
std::optional<double> ShowEngine::paldataPreviewValue(
    int fixtureId, const std::string& attribute) const {
    if (!paldataCaptured_ || !paldataHasPreview_) return std::nullopt;
    const std::string attr = upper(attribute);
    for (const PaldataEntry& e : paldataEntries_)
        if (e.fixtureId == fixtureId && e.attribute == attr)
            return e.previewValue;
    return std::nullopt;
}


// ---------------------------------------------------------------- cues
int ShowEngine::currentCueNumber() const {
    return (currentCueIndex_ >= 0 &&
            currentCueIndex_ < static_cast<int>(cueMetas_.size()))
        ? cueMetas_[static_cast<std::size_t>(currentCueIndex_)].number : 0;
}
std::vector<CueInfo> ShowEngine::cues() const {
    std::vector<CueInfo> out;
    if (const core::Sequence* seq = activeSequence())
        for (const auto& c : seq->cues())
            out.push_back({c.number, c.name, c.fadeIn, c.fadeOut, c.delay, c.follow,
                           c.followTime, c.number == currentCueNumber()});
    return out;
}
void ShowEngine::addCue(core::Cue cue) {
    activeSequenceRef().addCue(std::move(cue));
    rebuild();
}
bool ShowEngine::storeCueFromProgrammer(int number, std::string name, double fadeIn) {
    if (number <= 0) return false;
    core::Cue cue;
    cue.number = number; cue.name = std::move(name); cue.fadeIn = std::max(0.0, fadeIn);
    cue.values = project_.console.programmer.values();
    addCue(std::move(cue));
    return true;
}
void ShowEngine::setCueLevel(double v01) {
    if (cueLevel_ != clamp01(v01)) { cueLevel_ = clamp01(v01); bump(ChangeDomain::Playback); }
}

double ShowEngine::cueLayerValue(std::size_t slot, double now, bool& present) const {
    const bool hasTarget = currentCueIndex_ >= 0 &&
        cueTargetPresent_[static_cast<std::size_t>(currentCueIndex_)][slot] != 0;
    const double target = hasTarget
        ? cueTargetValues_[static_cast<std::size_t>(currentCueIndex_)][slot]
        : slots_[slot].defaultValue;
    const double elapsed = now - transitionStart_ - transitionDelay_;
    if (elapsed < 0) {  // still in delay: hold the "from" look
        present = cueFromPresent_[slot] != 0;
        return cueFromValues_[slot];
    }
    if (transitionFade_ <= 0 || elapsed >= transitionFade_) {
        present = hasTarget;
        return target;
    }
    const double t = elapsed / transitionFade_;
    const double from = cueFromPresent_[slot] ? cueFromValues_[slot]
                                              : slots_[slot].defaultValue;
    present = cueFromPresent_[slot] != 0 || hasTarget;
    return from + (target - from) * t;
}
void ShowEngine::captureCueFrom(double now) {
    for (std::size_t s = 0; s < slots_.size(); ++s) {
        bool present = false;
        cueFromValues_[s] = cueLayerValue(s, now, present);
        cueFromPresent_[s] = present ? 1 : 0;
    }
}
bool ShowEngine::startCueTransition(int newIndex, double fade, double delay) {
    captureCueFrom(time_);
    currentCueIndex_ = newIndex;
    transitionStart_ = time_;
    transitionFade_ = std::max(0.0, fade);
    transitionDelay_ = std::max(0.0, delay);
    bump(ChangeDomain::Playback);
    return true;
}
bool ShowEngine::go() {
    if (cueMetas_.empty()) return false;
    const int next = currentCueIndex_ + 1;
    if (next >= static_cast<int>(cueMetas_.size())) return false;  // already last
    const CueMeta& m = cueMetas_[static_cast<std::size_t>(next)];
    return startCueTransition(next, m.fadeIn, m.delay);
}
bool ShowEngine::back() {
    if (currentCueIndex_ < 0) return false;
    const CueMeta& leaving = cueMetas_[static_cast<std::size_t>(currentCueIndex_)];
    const int prev = currentCueIndex_ - 1;
    double fade = leaving.fadeOut;
    if (fade <= 0 && prev >= 0) fade = cueMetas_[static_cast<std::size_t>(prev)].fadeIn;
    return startCueTransition(prev, fade, 0.0);
}
bool ShowEngine::gotoCue(int number) {
    for (std::size_t i = 0; i < cueMetas_.size(); ++i)
        if (cueMetas_[i].number == number)
            return startCueTransition(static_cast<int>(i), cueMetas_[i].fadeIn,
                                      cueMetas_[i].delay);
    return false;
}
void ShowEngine::releaseCues() {
    if (currentCueIndex_ >= 0) {
        const double fade = cueMetas_[static_cast<std::size_t>(currentCueIndex_)].fadeOut;
        startCueTransition(-1, fade, 0.0);
    }
}
void ShowEngine::processFollow() {
    // Bounded chain: zero followTime cues cannot loop forever in one tick.
    for (std::size_t guard = 0; guard <= cueMetas_.size(); ++guard) {
        if (currentCueIndex_ < 0) return;
        const CueMeta& m = cueMetas_[static_cast<std::size_t>(currentCueIndex_)];
        if (!m.follow) return;
        if (currentCueIndex_ + 1 >= static_cast<int>(cueMetas_.size())) return;
        if (time_ < transitionStart_ + m.delay + m.followTime) return;
        if (!go()) return;
    }
}

// ---------------------------------------------------------------- effects
void ShowEngine::rebuildEffectsFromShadow() {
    flatEffects_.clear();
    for (auto& slot : slots_) slot.effectIndex = -1;
    for (const auto& fx : effectShadow_) {
        const int flatIdx = static_cast<int>(flatEffects_.size());
        flatEffects_.push_back({fx.phaser, fx.running});
        for (std::size_t i = 0; i < fx.fixtureIds.size(); ++i) {
            const int s = slotIndex(fx.fixtureIds[i], fx.attribute);
            if (s < 0) continue;
            Slot& slot = slots_[static_cast<std::size_t>(s)];
            slot.effectIndex = flatIdx;
            slot.effectPos = static_cast<int>(i);
            slot.effectCount = static_cast<int>(fx.fixtureIds.size());
        }
    }
}
bool ShowEngine::addEffect(core::EffectInstance effect) {
    if (effect.fixtureIds.empty() || effect.attribute.empty()) return false;
    bool anySlot = false;
    for (int fid : effect.fixtureIds)
        if (slotIndex(fid, effect.attribute) >= 0) anySlot = true;
    if (!anySlot) return false;
    if (!effects_.addEffect(effect)) return false;
    effectShadow_.push_back(std::move(effect));
    rebuildEffectsFromShadow();
    bump(ChangeDomain::Effects);
    return true;
}
bool ShowEngine::updateEffect(core::EffectInstance effect) {
    if (effect.fixtureIds.empty() || effect.attribute.empty()) return false;
    auto it = std::find_if(effectShadow_.begin(), effectShadow_.end(),
                           [&](const core::EffectInstance& e) {
                               return e.id == effect.id;
                           });
    if (it == effectShadow_.end()) return false;
    bool anySlot = false;
    for (int fid : effect.fixtureIds)
        if (slotIndex(fid, effect.attribute) >= 0) anySlot = true;
    if (!anySlot) return false;
    // EffectEngine has no replace: rebuild it from the shadow with the
    // entry swapped in place, so stack order (LTP winner) is preserved.
    *it = effect;
    effects_.clear();
    for (const auto& e : effectShadow_) effects_.addEffect(e);
    rebuildEffectsFromShadow();
    bump(ChangeDomain::Effects);
    return true;
}
bool ShowEngine::removeEffect(int effectId) {
    if (!effects_.removeEffect(effectId)) return false;
    effectShadow_.erase(std::remove_if(effectShadow_.begin(), effectShadow_.end(),
                                       [&](const core::EffectInstance& e) {
                                           return e.id == effectId;
                                       }),
                        effectShadow_.end());
    rebuildEffectsFromShadow();
    bump(ChangeDomain::Effects);
    return true;
}
bool ShowEngine::setEffectRunning(int effectId, bool running) {
    if (!effects_.setRunning(effectId, running)) return false;
    bool changed = false;
    for (auto& e : effectShadow_)
        if (e.id == effectId && e.running != running) { e.running = running; changed = true; }
    rebuildEffectsFromShadow();
    if (changed) bump(ChangeDomain::Effects);
    return true;
}

// ---------------------------------------------------------------- master
void ShowEngine::setGrandMaster(double v01) {
    if (grandMaster_ != clamp01(v01)) { grandMaster_ = clamp01(v01); bump(ChangeDomain::Master); }
}
void ShowEngine::setBlackout(bool on) {
    if (blackout_ != on) { blackout_ = on; bump(ChangeDomain::Master); }
}
void ShowEngine::setDirectorEnabled(bool enabled) {
    if (director_.enabled != enabled) { director_.enabled = enabled; bump(ChangeDomain::Director); }
}
void ShowEngine::setLedWallState(LedWallState state) {
    ledWall_ = std::move(state);
    bump(ChangeDomain::Director);
}

// ---------------------------------------------------------------- director
bool ShowEngine::loadNeuralModel(const std::string& path, std::string* error) {
    return mlp_.loadFromJsonFile(path, error);
}
void ShowEngine::setAudioState(AudioState state) {
    state.bpm = std::clamp(state.bpm, 20.0, 300.0);
    state.energy = clamp01(state.energy);
    state.bassRatio = clamp01(state.bassRatio);
    state.sectionConfidence = clamp01(state.sectionConfidence);
    audio_ = state;
    bump(ChangeDomain::Director);
}
bool ShowEngine::directorSimulate(const AudioState& audio, bool useNeural,
                                  std::string* error) {
    setAudioState(audio);
    return directorStep(useNeural, error);
}
bool ShowEngine::directorStep(bool useNeural, std::string* error) {
    audio::LightingIntent intent;
    double amplitude = 1.0, speed = 1.0;
    if (useNeural) {
        if (!mlp_.loaded()) {
            if (error) *error = "neural director model not loaded";
            return false;
        }
        // Build the 203-float window deterministically from the audio state:
        // 8 steps x 24 features + 4 rig features + 7 window stats (layout
        // documented in lumen/ai/neural_director.h).
        std::fill(mlpInput_.begin(), mlpInput_.end(), 0.0);
        const double energy = audio_.silence ? 0.02 : audio_.energy;
        const double tension = audio_.section == audio::Section::Build ? 0.85
            : audio_.section == audio::Section::Drop ? 0.6
            : audio_.section == audio::Section::Intro ? 0.2 : 0.45;
        for (int step = 0; step < 8; ++step) {
            double* f = &mlpInput_[static_cast<std::size_t>(step * 24)];
            const double swell = 0.85 + 0.15 * step / 7.0;
            f[0] = clamp01((audio_.bpm - 60.0) / 120.0);
            f[1] = clamp01(energy * swell);
            f[2] = clamp01(audio_.bassRatio * energy);          // sub
            f[3] = clamp01(audio_.bassRatio * energy * 1.1);    // bass
            f[4] = clamp01(energy * 0.7);                       // low-mid
            f[5] = clamp01(energy * 0.6);                       // mid
            f[6] = clamp01(energy * 0.45);                      // high-mid
            f[7] = clamp01(energy * 0.35);                      // high
            f[8] = clamp01(energy * 0.8);                       // onset density
            f[9] = clamp01(0.4 + 0.6 * energy);                 // beat strength
            f[10] = clamp01(0.3 + 0.5 * (1.0 - audio_.bassRatio));  // centroid
            f[11] = tension;
            f[12 + (static_cast<int>(audio_.section) % 8)] = 1.0;   // genre one-hot
            f[20] = 1.0;                                            // style one-hot
        }
        double* rig = &mlpInput_[192];
        std::size_t moving = 0;
        for (const auto& fi : fixtureInfos_) if (fi.hasPanTilt) ++moving;
        rig[0] = clamp01(static_cast<double>(fixtureInfos_.size()) / 64.0);
        rig[1] = fixtureInfos_.empty() ? 0.0
            : static_cast<double>(moving) / static_cast<double>(fixtureInfos_.size());
        rig[2] = 0.0;                       // no strobe fixtures in generic rig
        rig[3] = 12.0 / 30.0;               // stage width
        double* stats = &mlpInput_[196];
        stats[0] = energy; stats[1] = energy; stats[2] = 0.05;
        stats[3] = audio_.bassRatio; stats[4] = tension;
        stats[5] = clamp01((audio_.bpm - 60.0) / 120.0); stats[6] = energy;

        const ai::DirectorPrediction pred = mlp_.predict(mlpInput_);
        intent.palette = {hsvToRgb(pred.hue, 0.85, 1.0),
                          hsvToRgb(pred.hue + 0.5, 0.85, 1.0)};
        if (pred.contrast > 0.66) intent.palette.push_back({1.0, 1.0, 1.0});
        intent.intensity = clamp01(pred.intensity);
        intent.movement = static_cast<audio::Movement>(std::clamp(pred.movement, 0, 4));
        intent.spatial = static_cast<audio::Spatial>(std::clamp(pred.spatial, 0, 4));
        intent.transition = static_cast<audio::Transition>(std::clamp(pred.transition, 0, 2));
        intent.strobeHz = pred.strobeLevel > 0.5 ? pred.strobeLevel * 8.0 : 0.0;
        intent.confidence = clamp01(pred.sectionConfidence);
        intent.provenance = pred.provenance + "; section=" +
            ai::NeuralDirectorModel::sectionLabels()[static_cast<std::size_t>(
                std::clamp(pred.section, 0, 7))];
        amplitude = clamp01(pred.amplitude) * 1.5;
        speed = 0.25 + clamp01(pred.speed) * 1.75;
    } else {
        audio::DirectorInput in;
        in.section = audio_.section;
        in.sectionConfidence = audio_.sectionConfidence;
        in.bpm = audio_.bpm;
        in.beatPhase = std::fmod(time_ * audio_.bpm / 60.0, 1.0);
        in.rms = audio_.silence ? 0.0 : audio_.energy * 0.4;  // decide(): energy=rms*2.5
        in.bassRatio = audio_.bassRatio;
        in.onset = !audio_.silence && audio_.energy > 0.5;
        in.silence = audio_.silence;
        in.mode = audio::DirectorMode::Live;
        intent = ruleDirector_.decide(in, profiles_.active());
    }
    audio::SafetyState safetyState;
    safetyState.blackout = blackout_;
    auto guarded = safety_.apply(intent, safetyState);
    director_.intent = std::move(guarded.intent);
    director_.safetyViolations = std::move(guarded.violations);
    director_.neuralUsed = useNeural;
    director_.amplitude = amplitude;
    director_.speed = speed;
    director_.enabled = true;
    bump(ChangeDomain::Director);
    return true;
}

// ---------------------------------------------------------------- stage
bool ShowEngine::setFixturePosition(int fixtureId, StagePosition pos) {
    if (fixtureIndex(fixtureId) < 0) return false;
    stagePositions_[fixtureId] = pos;
    bump(ChangeDomain::Patch);
    return true;
}
std::optional<StagePosition> ShowEngine::fixturePosition(int fixtureId) const {
    auto it = stagePositions_.find(fixtureId);
    return it == stagePositions_.end() ? std::nullopt
                                       : std::optional<StagePosition>(it->second);
}

// ---------------------------------------------------------------- rendering
// Allocation-free: reads flat tables + scratch, writes rotating frame slots.
void ShowEngine::renderFrame() {
    // Director per-fixture scratch (palette cycling, spatial weight, movement).
    if (director_.enabled) {
        const auto& intent = director_.intent;
        const double beatPhase = std::fmod(time_ * audio_.bpm / 60.0, 1.0);
        const double phase = beatPhase * 2.0 * 3.141592653589793 * director_.speed;
        const std::size_t paletteSize = intent.palette.empty() ? 1 : intent.palette.size();
        for (std::size_t i = 0; i < fixtureInfos_.size(); ++i) {
            DirectorFixtureScratch& s = directorScratch_[i];
            double weight = 1.0;
            switch (intent.spatial) {
                case audio::Spatial::CenterFocus: {
                    const double frac = fixtureInfos_.size() > 1
                        ? static_cast<double>(i) / static_cast<double>(fixtureInfos_.size() - 1)
                        : 0.5;
                    weight = (frac > 0.33 && frac < 0.67) ? 1.0 : 0.35;
                    break;
                }
                case audio::Spatial::Alternating: weight = (i % 2 == 0) ? 1.0 : 0.45; break;
                case audio::Spatial::Zones: weight = (i % 3 == 2) ? 0.7 : 1.0; break;
                default: break;
            }
            const audio::Rgb col = intent.palette.empty()
                ? audio::Rgb{1, 1, 1} : intent.palette[i % paletteSize];
            const double level = clamp01(intent.intensity * weight);
            s.dimmer = level;
            // Fixtures without a dimmer get intensity folded into colour
            // (virtual dimmer); with a dimmer, colour stays full.
            const double colourScale = fixtureInfos_[i].hasDimmer ? 1.0 : level;
            s.r = clamp01(col.r * colourScale);
            s.g = clamp01(col.g * colourScale);
            s.b = clamp01(col.b * colourScale);
            s.w = std::min({s.r, s.g, s.b});
            double pan = 0.0, tilt = 0.0;
            const double src = static_cast<double>(i);
            switch (intent.movement) {
                case audio::Movement::SlowSweep:
                    pan = 0.6 * std::sin(phase * 0.25 + src);
                    tilt = 0.2 * std::cos(phase * 0.25);
                    break;
                case audio::Movement::BeatPulse:
                    tilt = 0.35 * std::sin(phase);
                    break;
                case audio::Movement::FastChase:
                    pan = 0.9 * std::sin(phase + src * 1.7);
                    tilt = 0.5 * std::cos(phase * 2.0 + src);
                    break;
                case audio::Movement::StrobeBurst:
                    pan = 0.4 * std::sin(phase * 2.0 + src);
                    break;
                case audio::Movement::Static: break;
            }
            if (intent.spatial == audio::Spatial::Symmetric && i % 2 == 1) pan = -pan;
            s.pan = clamp01(0.5 + 0.45 * pan * director_.amplitude);
            s.tilt = clamp01(0.5 + 0.45 * tilt * director_.amplitude);
            s.strobe = clamp01(intent.strobeHz / 10.0);
        }
    }

    if (executorOutput_.executorCount() > 0) {
        if (executorValues_.size() == executorOutput_.slotCount() &&
            executorPresent_.size() == executorOutput_.slotCount()) {
            executorOutput_.evaluateExecutorLayer(time_, executorValues_,
                                                   executorPresent_);
        } else {
            std::fill(executorPresent_.begin(), executorPresent_.end(), 0);
        }
    }

    auto& frameSlot = frameSlots_[nextFrameSlot_];
    nextFrameSlot_ = (nextFrameSlot_ + 1) % frameSlots_.size();
    for (auto& u : frameSlot) { u.requested.fill(0); u.effective.fill(0); }

    for (std::size_t si = 0; si < slots_.size(); ++si) {
        const Slot& slot = slots_[si];
        double value = slot.defaultValue;  // default layer (pri 0, LTP)

        bool cuePresent = false;
        double cueValue = cueLayerValue(si, time_, cuePresent);
        if (cuePresent) {
            if (slot.isDimmer) cueValue *= cueLevel_;
            value = slot.isDimmer ? std::max(value, cueValue) : cueValue;
        }
        if (si < executorSlotForShowSlot_.size()) {
            const int es = executorSlotForShowSlot_[si];
            if (es >= 0 &&
                static_cast<std::size_t>(es) < executorPresent_.size() &&
                static_cast<std::size_t>(es) < executorValues_.size() &&
                executorPresent_[static_cast<std::size_t>(es)]) {
                const double executorValue =
                    executorValues_[static_cast<std::size_t>(es)];
                value = slot.isDimmer ? std::max(value, executorValue)
                                      : executorValue;
            }
        }
        if (director_.enabled && slot.directorRole != DirectorRole::None) {
            const DirectorFixtureScratch& s =
                directorScratch_[static_cast<std::size_t>(slot.fixtureIndex)];
            double directorValue = value;
            switch (slot.directorRole) {
                case DirectorRole::Dimmer: directorValue = s.dimmer; break;
                case DirectorRole::Red: directorValue = s.r; break;
                case DirectorRole::Green: directorValue = s.g; break;
                case DirectorRole::Blue: directorValue = s.b; break;
                case DirectorRole::White: directorValue = s.w; break;
                case DirectorRole::Pan: directorValue = s.pan; break;
                case DirectorRole::Tilt: directorValue = s.tilt; break;
                case DirectorRole::Strobe: directorValue = s.strobe; break;
                case DirectorRole::Shutter: directorValue = s.dimmer > 0 ? 1.0 : 0.0; break;
                case DirectorRole::None: break;
            }
            // DIMMER merges HTP against lower layers; everything else LTP.
            value = slot.isDimmer ? std::max(value, directorValue) : directorValue;
        }
        if (slot.effectIndex >= 0) {
            const FlatEffect& fx = flatEffects_[static_cast<std::size_t>(slot.effectIndex)];
            if (fx.running)
                value = fx.phaser.evaluate(static_cast<std::size_t>(slot.effectPos),
                                           static_cast<std::size_t>(slot.effectCount), time_);
        }
        // Fx-snapshot pri 35 (LTP, DIMMER downwards too): the adopted
        // frozen editor look replaces cue/executor/director/core
        // effects on its track attributes only; non-track attributes
        // have no entry and keep the merged value below untouched.
        if (si < fxSnapshotPresent_.size() && fxSnapshotPresent_[si])
            value = fxSnapshotValues_[si];
        // Merged underlying output (pri <= 35): the base a sneak
        // start captures. Highlight/park/GM/blackout excluded.
        if (si < belowProgrammerValues_.size())
            belowProgrammerValues_[si] = clamp01(value);
        // Sneak pri 38 (LTP): timed release fade from the captured
        // programmer value to the captured base. Below programmer
        // (a fresh tweak wins), above fx-snapshot/effects/cue/
        // executor/director; highlight/park/GM/blackout above.
        if (si < sneakPresent_.size() && sneakPresent_[si]) {
            const double elapsed = time_ - sneakStartTime_;
            const double local = sneakDuration_ <= 0.0
                ? (elapsed >= sneakDelays_[si] ? 1.0 : 0.0)
                : (elapsed - sneakDelays_[si]) / sneakDuration_;
            value = sneakFromValues_[si] +
                    (sneakBaseValues_[si] - sneakFromValues_[si]) *
                        sneakCurveAt(sneakCurve_, local);
        }
        if (programmerPresent_[si]) value = programmerValues_[si];  // LTP override
        // Highlight pri 45 (DIMMER only, dynamic): focused = level,
        // every other patched DIMMER scaled by the merged value below
        // (Highlight) or zeroed (Solo). Park/GM/blackout sit above.
        if (si < highlightPresent_.size()) {
            highlightPresent_[si] = 0;
            highlightRole_[si] = 0;
            if (highlightActive() && slot.isDimmer) {
                const bool focused =
                    static_cast<std::size_t>(slot.fixtureIndex) <
                        highlightFocusByFixture_.size() &&
                    highlightFocusByFixture_[
                        static_cast<std::size_t>(slot.fixtureIndex)] != 0;
                const double factor =
                    highlightMode_ == HighlightMode::Solo
                        ? 0.0 : highlightOthers_;
                value = focused ? highlightLevel_ : value * factor;
                highlightPresent_[si] = 1;
                highlightValues_[si] = clamp01(value);
                highlightRole_[si] = static_cast<char>(
                    focused ? 1
                            : (highlightMode_ == HighlightMode::Solo ? 3 : 2));
            }
        }
        if (si < parkPresent_.size() && parkPresent_[si])
            value = parkValues_[si];  // park pri 50: immune to layers below

        value = clamp01(value);
        const double effective = blackout_ ? 0.0
            : value * (slot.gmScaled ? grandMaster_ : 1.0);
        liveValues_[si] = value;
        effectiveValues_[si] = clamp01(effective);
        UniverseFrame& u = frameSlot[static_cast<std::size_t>(slot.universeIndex)];
        const std::uint32_t maxV = core::DmxEngine::maxValueForBits(slot.bits);
        const std::uint32_t reqInt =
            static_cast<std::uint32_t>(std::llround(value * maxV));
        const std::uint32_t effInt =
            static_cast<std::uint32_t>(std::llround(clamp01(effective) * maxV));
        const int width = slot.bits / 8;
        for (int b = 0; b < width; ++b) {
            const int shift = slot.bits - 8 - b * 8;
            const std::size_t ch = static_cast<std::size_t>(slot.channelOffset + b);
            u.requested[ch] = static_cast<std::uint8_t>((reqInt >> shift) & 0xFFu);
            u.effective[ch] = static_cast<std::uint8_t>((effInt >> shift) & 0xFFu);
        }
    }

    currentView_.frame = frame_;
    currentView_.timeSeconds = time_;
    currentView_.grandMaster = grandMaster_;
    currentView_.blackout = blackout_;
    currentView_.cueNumber = currentCueNumber();
    currentView_.universes = std::span<const UniverseFrame>(frameSlot.data(), frameSlot.size());
}

FrameView ShowEngine::tick(double dtSeconds) {
    if (dtSeconds > 0) time_ += dtSeconds;
    processFollow();
    if (sneakRunning()) {
        const double total = sneakDuration_ +
            sneakStagger_ * static_cast<double>(
                                sneakTargets_.empty()
                                    ? 0 : sneakTargets_.size() - 1);
        if (time_ - sneakStartTime_ >= total) {
            // Auto-complete on the virtual clock: layer off, live
            // underlying revealed. No history push here (tick stays
            // allocation-free); undo still undoes the start, redo
            // reapplies this completed state.
            sneakPhase_ = SneakPhase::Completed;
            sneakFrozenElapsed_ = total;
            std::fill(sneakPresent_.begin(), sneakPresent_.end(), 0);
        }
        bump(ChangeDomain::Sneak);  // progress binds like playback
    }
    ++frame_;
    renderFrame();
    bump(ChangeDomain::Frame);
    const PlaybackState pb = playbackState();
    if (pb.transitionActive || pb.followRemainingSeconds >= 0)
        bump(ChangeDomain::Playback);
    if (executorOutput_.executorCount() > 0 &&
        executorOutput_.activeExecutorCount(time_) > 0)
        bump(ChangeDomain::Playback);
    return currentView_;
}
FrameView ShowEngine::runFrames(int frames) {
    for (int i = 0; i < frames; ++i) tick(kFramePeriodSeconds);
    return currentView_;
}
FrameView ShowEngine::advance(double seconds) {
    const int frames = static_cast<int>(std::llround(seconds / kFramePeriodSeconds));
    return runFrames(std::max(0, frames));
}
OwnedFrame ShowEngine::copyFrame() const {
    OwnedFrame out;
    out.frame = currentView_.frame;
    out.timeSeconds = currentView_.timeSeconds;
    out.grandMaster = currentView_.grandMaster;
    out.blackout = currentView_.blackout;
    out.cueNumber = currentView_.cueNumber;
    out.universes.assign(currentView_.universes.begin(), currentView_.universes.end());
    return out;
}

// ---------------------------------------------------------------- DMX mirror
const core::DmxEngine& ShowEngine::syncToDmxEngine() {
    dmxMirror_ = core::DmxEngine{};
    for (int u : universeIds_) dmxMirror_.addUniverse(u);
    dmxMirror_.addLayer("default", 0);
    dmxMirror_.addLayer("cue", 10);
    dmxMirror_.addLayer("executor", 15);
    dmxMirror_.addLayer("director", 20);
    dmxMirror_.addLayer("effects", 30);
    dmxMirror_.addLayer("fx-snapshot", 35);
    dmxMirror_.addLayer("sneak", 38);
    dmxMirror_.addLayer("programmer", 40);
    dmxMirror_.addLayer("highlight", 45);
    dmxMirror_.addLayer("park", 50);
    dmxMirror_.setTime(time_);
    // Requested values only (see header): GM/blackout stay in ShowEngine.
    auto write = [&](const char* layer, std::size_t si, double v, bool htp) {
        const Slot& slot = slots_[si];
        const int universe = fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)].universe;
        dmxMirror_.setAttributeNormalized(layer, universe, slot.channelOffset + 1,
                                          slot.bits, clamp01(v),
                                          htp ? core::MergeMode::Htp : core::MergeMode::Ltp);
    };
    std::vector<double> executorValues;
    std::vector<char> executorPresent;
    if (executorOutput_.executorCount() > 0) {
        executorValues.assign(executorOutput_.slotCount(), 0.0);
        executorPresent.assign(executorOutput_.slotCount(), 0);
        executorOutput_.evaluateExecutorLayer(time_, executorValues,
                                               executorPresent);
    }
    for (std::size_t si = 0; si < slots_.size(); ++si) {
        const Slot& slot = slots_[si];
        double below = slot.defaultValue;  // merged value under highlight
        write("default", si, slot.defaultValue, false);
        bool cuePresent = false;
        double cueValue = cueLayerValue(si, time_, cuePresent);
        if (cuePresent) {
            if (slot.isDimmer) cueValue *= cueLevel_;
            below = slot.isDimmer ? std::max(below, cueValue) : cueValue;
            write("cue", si, cueValue, slot.isDimmer);
        }
        if (si < executorSlotForShowSlot_.size()) {
            const int es = executorSlotForShowSlot_[si];
            if (es >= 0 &&
                static_cast<std::size_t>(es) < executorPresent.size() &&
                static_cast<std::size_t>(es) < executorValues.size() &&
                executorPresent[static_cast<std::size_t>(es)]) {
                below = slot.isDimmer
                    ? std::max(below,
                               executorValues[static_cast<std::size_t>(es)])
                    : executorValues[static_cast<std::size_t>(es)];
                write("executor", si,
                      executorValues[static_cast<std::size_t>(es)],
                      slot.isDimmer);
            }
        }
        if (director_.enabled && slot.directorRole != DirectorRole::None) {
            const DirectorFixtureScratch& s =
                directorScratch_[static_cast<std::size_t>(slot.fixtureIndex)];
            double v = slot.defaultValue;
            switch (slot.directorRole) {
                case DirectorRole::Dimmer: v = s.dimmer; break;
                case DirectorRole::Red: v = s.r; break;
                case DirectorRole::Green: v = s.g; break;
                case DirectorRole::Blue: v = s.b; break;
                case DirectorRole::White: v = s.w; break;
                case DirectorRole::Pan: v = s.pan; break;
                case DirectorRole::Tilt: v = s.tilt; break;
                case DirectorRole::Strobe: v = s.strobe; break;
                case DirectorRole::Shutter: v = s.dimmer > 0 ? 1.0 : 0.0; break;
                case DirectorRole::None: break;
            }
            below = slot.isDimmer ? std::max(below, v) : v;
            write("director", si, v, slot.isDimmer);
        }
        if (slot.effectIndex >= 0) {
            const FlatEffect& fx = flatEffects_[static_cast<std::size_t>(slot.effectIndex)];
            if (fx.running) {
                below = fx.phaser.evaluate(
                    static_cast<std::size_t>(slot.effectPos),
                    static_cast<std::size_t>(slot.effectCount), time_);
                write("effects", si, below, false);
            }
        }
        if (si < fxSnapshotPresent_.size() && fxSnapshotPresent_[si]) {
            below = fxSnapshotValues_[si];
            write("fx-snapshot", si, fxSnapshotValues_[si], false);
        }
        if (si < sneakPresent_.size() && sneakPresent_[si]) {
            const double elapsed = time_ - sneakStartTime_;
            const double local = sneakDuration_ <= 0.0
                ? (elapsed >= sneakDelays_[si] ? 1.0 : 0.0)
                : (elapsed - sneakDelays_[si]) / sneakDuration_;
            below = clamp01(sneakFromValues_[si] +
                            (sneakBaseValues_[si] -
                             sneakFromValues_[si]) *
                                sneakCurveAt(sneakCurve_, local));
            write("sneak", si, below, false);
        }
        if (programmerPresent_[si]) {
            below = programmerValues_[si];
            write("programmer", si, programmerValues_[si], false);
        }
        if (highlightActive() && slot.isDimmer) {
            const bool focused =
                static_cast<std::size_t>(slot.fixtureIndex) <
                    highlightFocusByFixture_.size() &&
                highlightFocusByFixture_[
                    static_cast<std::size_t>(slot.fixtureIndex)] != 0;
            const double factor = highlightMode_ == HighlightMode::Solo
                                      ? 0.0 : highlightOthers_;
            write("highlight", si,
                  focused ? highlightLevel_ : below * factor, false);
        }
        if (si < parkPresent_.size() && parkPresent_[si])
            write("park", si, parkValues_[si], false);
    }
    return dmxMirror_;
}

playback2::Status ShowEngine::unassignExecutor(int page, int slot) {
    return executorStatus(executorOutput_.playback().unassign(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::moveExecutor(playback2::ExecId from,
                                            playback2::ExecId to,
                                            bool overwrite) {
    return executorStatus(
        executorOutput_.playback().moveExecutor(from, to, overwrite));
}

playback2::Status ShowEngine::swapExecutors(playback2::ExecId a,
                                             playback2::ExecId b) {
    return executorStatus(executorOutput_.playback().swapExecutors(a, b));
}

playback2::Status ShowEngine::addExecutorPage(playback2::Page page) {
    return executorStatus(executorOutput_.playback().addPage(page));
}

playback2::Status ShowEngine::removeExecutorPage(int number) {
    return executorStatus(executorOutput_.playback().removePage(number));
}

playback2::Status ShowEngine::copyExecutorPage(int from, int to,
                                                bool overwrite) {
    return executorStatus(
        executorOutput_.playback().copyPage(from, to, overwrite));
}

playback2::Status ShowEngine::setExecutorPage(
    int number, playback2::PageChangeMode mode) {
    return executorStatus(
        executorOutput_.playback().setPage(number, time_, mode));
}

playback2::Status ShowEngine::nextExecutorPage(
    playback2::PageChangeMode mode) {
    return executorStatus(executorOutput_.playback().nextPage(time_, mode));
}

playback2::Status ShowEngine::prevExecutorPage(
    playback2::PageChangeMode mode) {
    return executorStatus(executorOutput_.playback().prevPage(time_, mode));
}

int ShowEngine::currentExecutorPage() const {
    return executorOutput_.playback().currentPage();
}

playback2::Status ShowEngine::executorGo(int page, int slot) {
    return executorStatus(
        executorOutput_.playback().go(playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorGo(int page, int slot,
                                          double fadeOverride) {
    return executorStatus(executorOutput_.playback().go(
        playback2::ExecId{page, slot}, time_, fadeOverride));
}

playback2::Status ShowEngine::executorGoBack(int page, int slot,
                                              double fadeOverride) {
    return executorStatus(executorOutput_.playback().goBack(
        playback2::ExecId{page, slot}, time_, fadeOverride));
}

playback2::Status ShowEngine::executorGotoCue(int page, int slot,
                                               double cueNumber,
                                               double fadeOverride) {
    return executorStatus(executorOutput_.playback().gotoCue(
        playback2::ExecId{page, slot}, cueNumber, time_, fadeOverride));
}

playback2::Status ShowEngine::executorAssertCue(int page, int slot) {
    return executorStatus(executorOutput_.playback().assertCue(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorRelease(int page, int slot) {
    return executorStatus(executorOutput_.playback().release(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorRelease(
    int page, int slot, playback2::ReleaseMode mode, double fade) {
    return executorStatus(executorOutput_.playback().release(
        playback2::ExecId{page, slot}, time_, mode, fade));
}

int ShowEngine::executorReleaseAll(
    const playback2::ReleaseAllOptions& options) {
    const int released = executorOutput_.playback().releaseAll(time_, options);
    if (released > 0) bump(ChangeDomain::Playback);
    return released;
}

playback2::Status ShowEngine::executorPause(int page, int slot, bool paused) {
    return executorStatus(executorOutput_.playback().pause(
        playback2::ExecId{page, slot}, time_, paused));
}

playback2::Status ShowEngine::executorButton(int page, int slot, bool pressed) {
    return executorStatus(executorOutput_.playback().button(
        playback2::ExecId{page, slot}, pressed, time_));
}

playback2::Status ShowEngine::executorSetFlash(int page, int slot, bool on) {
    return executorStatus(executorOutput_.playback().setFlash(
        playback2::ExecId{page, slot}, on, time_));
}

playback2::Status ShowEngine::executorSetSwap(int page, int slot, bool on) {
    return executorStatus(executorOutput_.playback().setSwap(
        playback2::ExecId{page, slot}, on, time_));
}

playback2::Status ShowEngine::executorSetTemp(int page, int slot, bool held) {
    return executorStatus(executorOutput_.playback().setTemp(
        playback2::ExecId{page, slot}, held, time_));
}

playback2::Status ShowEngine::executorSetFader(int page, int slot,
                                                double value01) {
    return executorStatus(executorOutput_.playback().setFader(
        playback2::ExecId{page, slot}, value01, time_));
}

playback2::Status ShowEngine::executorSetFaderPhysical(int page, int slot,
                                                        double value01) {
    return executorStatus(executorOutput_.playback().setFaderPhysical(
        playback2::ExecId{page, slot}, value01, time_));
}

playback2::Status ShowEngine::executorKillOthers(int page, int slot) {
    return executorStatus(executorOutput_.playback().killOthers(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorSetChaseRunning(int page, int slot,
                                                       bool running) {
    return executorStatus(executorOutput_.playback().setChaseRunning(
        playback2::ExecId{page, slot}, running, time_));
}

playback2::Status ShowEngine::executorChaseStep(int page, int slot) {
    return executorStatus(executorOutput_.playback().chaseStep(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorTap(int page, int slot) {
    return executorStatus(executorOutput_.playback().tap(
        playback2::ExecId{page, slot}, time_));
}

playback2::Status ShowEngine::executorSetChaseBpm(int page, int slot,
                                                   double bpm) {
    return executorStatus(executorOutput_.playback().setChaseBpm(
        playback2::ExecId{page, slot}, bpm, time_));
}

void ShowEngine::executorTapGlobal() {
    executorOutput_.playback().tapGlobal(time_);
    bump(ChangeDomain::Playback);
}

double ShowEngine::executorGlobalBpm() const {
    return executorOutput_.playback().globalBpm();
}

void ShowEngine::executorSyncBeat(double bpm) {
    executorOutput_.playback().syncBeat(time_, bpm);
    bump(ChangeDomain::Playback);
}

void ShowEngine::executorSetGlobalRate(double rate) {
    executorOutput_.playback().setGlobalRate(rate);
    bump(ChangeDomain::Playback);
}

double ShowEngine::executorGlobalRate() const {
    return executorOutput_.playback().globalRate();
}

playback2::Status ShowEngine::removeExecutorSequence(int sequenceId) {
    return executorStatus(executorOutput_.playback().removeSequence(sequenceId));
}

playback2::Status ShowEngine::removeExecutorCue(int sequenceId,
                                                 double cueNumber) {
    return executorStatus(
        executorOutput_.playback().removeCue(sequenceId, cueNumber));
}

// ---------------------------------------------------------------- diagnostics
EngineDiagnostics ShowEngine::diagnostics() const {
    EngineDiagnostics d;
    d.frame = frame_; d.timeSeconds = time_;
    d.fixtureCount = fixtureInfos_.size();
    d.universeCount = universeIds_.size();
    d.attributeSlots = slots_.size();
    d.activeChannels = currentView_.activeChannels();
    d.cueNumber = currentCueNumber();
    d.grandMaster = grandMaster_; d.blackout = blackout_;
    d.directorEnabled = director_.enabled;
    d.directorNeural = director_.neuralUsed;
    d.effectCount = effects_.effectCount();
    d.executorCount = executorOutput_.executorCount();
    d.activeExecutorCount = executorOutput_.activeExecutorCount(time_);
    for (char p : programmerPresent_) if (p) ++d.programmerValues;
    d.parkCount = parkEntries_.size();
    d.parkActiveCount = parkActiveCount();
    d.fxSnapshotCount = fxSnapshotEntries_.size();
    d.fxSnapshotActiveCount = fxSnapshotActiveCount();
    d.fxSnapshotInactive = d.fxSnapshotCount - d.fxSnapshotActiveCount;
    const HighlightState hl = highlightState();
    d.highlightActive = highlightActive();
    d.highlightSelection = hl.selection.size();
    d.highlightFocusActive = hl.focusActive;
    d.highlightDimmedActive = hl.dimmedActive;
    d.highlightInactive = hl.inactive;
    const AlignFanState af = alignFanState();
    d.alignFanCaptured = af.captured;
    d.alignFanCount = af.entries.size();
    d.alignFanActiveCount = af.activeCount;
    d.alignFanInactive = af.inactive;
    d.alignFanChangedCount = af.changedCount;
    d.alignFanStaleCount = af.staleCount;
    d.alignFanHasPreview = af.hasPreview;
    d.alignFanHasPhase = af.hasPhase;
    d.alignFanCanApply = af.canApply;
    const BlindState bl = blindState();
    d.blindCaptured = bl.captured;
    d.blindCount = bl.entries.size();
    d.blindActiveCount = bl.activeCount;
    d.blindInactive = bl.inactive;
    d.blindDiffCount = bl.diffCount;
    d.blindConflictCount = bl.conflictCount;
    d.blindCanApply = bl.canApply;
    const HomeState hm = homeState();
    d.homeCaptured = hm.captured;
    d.homeCount = hm.entries.size();
    d.homeActiveCount = hm.activeCount;
    d.homeInactive = hm.inactive;
    d.homeChangedCount = hm.changedCount;
    d.homeStaleCount = hm.staleCount;
    d.homeDefaultsCount = hm.defaults.size();
    d.homeHasPreview = hm.hasPreview;
    d.homeCanApply = hm.canApply;
    const CloneState cl = cloneState();
    d.cloneCaptured = cl.captured;
    d.cloneCount = cl.entries.size();
    d.cloneActiveCount = cl.activeCount;
    d.cloneInactive = cl.inactive;
    d.cloneChangedCount = cl.changedCount;
    d.cloneStaleCount = cl.staleCount;
    d.cloneHasPreview = cl.hasPreview;
    d.cloneCanApply = cl.canApply;
    const ProgdataState pd = progdataState();
    d.progdataCaptured = pd.captured;
    d.progdataCount = pd.entries.size();
    d.progdataActiveCount = pd.activeCount;
    d.progdataInactive = pd.inactive;
    d.progdataChangedCount = pd.changedCount;
    d.progdataStaleCount = pd.staleCount;
    d.progdataMissingSlotCount = pd.missingSlotCount;
    d.progdataGroupCount = pd.profile.registry.groups().size();
    d.progdataSelectionCount = pd.profile.registry.selections().size();
    d.progdataTemplateCount = pd.profile.templates.size();
    d.progdataStoredCount = pd.profile.programmer.size();
    d.progdataHasPreview = pd.hasPreview;
    d.progdataCanApply = pd.canApply;
    const AttrdataState ad = attrdataState();
    d.attrdataCaptured = ad.captured;
    d.attrdataCount = ad.entries.size();
    d.attrdataActiveCount = ad.activeCount;
    d.attrdataInactive = ad.inactive;
    d.attrdataChangedCount = ad.changedCount;
    d.attrdataStaleCount = ad.staleCount;
    d.attrdataMissingSlotCount = ad.missingSlotCount;
    d.attrdataUnsupportedCount = ad.unsupportedCount;
    d.attrdataAttributeCount = ad.profile.registry.size();
    d.attrdataColorCount = ad.profile.colors.search().size();
    d.attrdataPresetCount = ad.profile.presets.all().size();
    d.attrdataTemplateCount = ad.profile.templates.all().size();
    d.attrdataHasPreview = ad.hasPreview;
    d.attrdataCanApply = ad.canApply;
    const PaldataState pl = paldataState();
    d.paldataCaptured = pl.captured;
    d.paldataCount = pl.entries.size();
    d.paldataActiveCount = pl.activeCount;
    d.paldataInactive = pl.inactive;
    d.paldataChangedCount = pl.changedCount;
    d.paldataStaleCount = pl.staleCount;
    d.paldataMissingSlotCount = pl.missingSlotCount;
    d.paldataPaletteCount = pl.profile.registry.size();
    d.paldataTemplateCount = pl.profile.templates.size();
    {
        const auto stats = pl.profile.registry.stats();
        d.paldataLockedCount = stats.locked;
        d.paldataFavoriteCount = stats.favorites;
    }
    d.paldataHasPreview = pl.hasPreview;
    d.paldataCanApply = pl.canApply;
    const MacrodataState md = macrodataState();
    d.macrodataCaptured = md.captured;
    d.macrodataCount = md.entries.size();
    d.macrodataChangedCount = md.changedCount;
    d.macrodataStaleCount = md.staleCount;
    d.macrodataLockedCount = md.lockedCount;
    d.macrodataMacroCount = md.profile.registry.size();
    d.macrodataLiveCount = md.live.size();
    d.macrodataTemplateCount = md.profile.registry.templates().size();
    d.macrodataPresetCount = md.profile.registry.presets().size();
    {
        const auto stats = md.profile.registry.stats();
        d.macrodataTriggerCount = stats.triggers;
    }
    d.macrodataHasPreview = md.hasPreview;
    d.macrodataCanApply = md.canApply;
    const TeachdataState td = teachdataState();
    d.teachdataCaptured = td.captured;
    d.teachdataCount = td.entries.size();
    d.teachdataChangedCount = td.changedCount;
    d.teachdataStaleCount = td.staleCount;
    d.teachdataLockedCount = td.lockedCount;
    d.teachdataExampleCount = td.profile.registry.size();
    d.teachdataLiveCount = td.live.size();
    d.teachdataTemplateCount = td.profile.registry.stats().templates;
    d.teachdataSessionCount = td.profile.registry.stats().sessions;
    for (const teachdata::Example& e :
         td.profile.registry.examples())
        if (e.builtin) ++d.teachdataBuiltinCount;
    d.teachdataHasPreview = td.hasPreview;
    d.teachdataCanApply = td.canApply;
    const UserdataState ud = userdataState();
    d.userdataCaptured = ud.captured;
    d.userdataCount = ud.entries.size();
    d.userdataChangedCount = ud.changedCount;
    d.userdataStaleCount = ud.staleCount;
    d.userdataLockedCount = ud.lockedCount;
    d.userdataProfileCount = ud.profile.store.profile_count();
    d.userdataLiveCount = ud.live.profile_count() +
                          ud.live.template_count() +
                          ud.live.session_count();
    d.userdataTemplateCount = ud.profile.store.template_count();
    d.userdataSessionCount = ud.profile.store.session_count();
    d.userdataHasPreview = ud.hasPreview;
    d.userdataCanApply = ud.canApply;
    const TcdataState tcd = tcdataState();
    d.tcdataCaptured = tcd.captured;
    d.tcdataCount = tcd.entries.size();
    d.tcdataChangedCount = tcd.changedCount;
    d.tcdataStaleCount = tcd.staleCount;
    d.tcdataLockedCount = tcd.lockedCount;
    d.tcdataCueCount = tcd.profile.registry.size();
    d.tcdataLiveCount = 1 + tcd.live.size() +
                        tcd.live.templates().size();
    d.tcdataTemplateCount = tcd.profile.registry.templates().size();
    d.tcdataEnabledCount = tcd.profile.registry.stats().enabled;
    d.tcdataHasPreview = tcd.hasPreview;
    d.tcdataCanApply = tcd.canApply;
    const BeatdataState bdd = beatdataState();
    d.beatdataCaptured = bdd.captured;
    d.beatdataCount = bdd.entries.size();
    d.beatdataChangedCount = bdd.changedCount;
    d.beatdataStaleCount = bdd.staleCount;
    d.beatdataLockedCount = bdd.lockedCount;
    d.beatdataProfileCount = bdd.profile.catalog.profile_count();
    d.beatdataLiveCount = bdd.live.profile_count() +
                          bdd.live.presets().size();
    d.beatdataPresetCount = bdd.profile.catalog.presets().size();
    d.beatdataGridCount = bdd.profile.catalog.stats().grids;
    d.beatdataHasPreview = bdd.hasPreview;
    d.beatdataCanApply = bdd.canApply;
    const CmddataState cdd = cmddataState();
    d.cmddataCaptured = cdd.captured;
    d.cmddataCount = cdd.entries.size();
    d.cmddataChangedCount = cdd.changedCount;
    d.cmddataStaleCount = cdd.staleCount;
    d.cmddataLockedCount = cdd.lockedCount;
    d.cmddataCommandCount = cdd.profile.library.commands.size();
    d.cmddataLiveCount = cdd.live.commands.size() +
                         cdd.live.macros.size() +
                         cdd.live.presets.size() +
                         cdd.live.templates.size();
    d.cmddataMacroCount = cdd.profile.library.macros.size();
    d.cmddataPresetCount = cdd.profile.library.presets.size();
    d.cmddataTemplateCount = cdd.profile.library.templates.size();
    d.cmddataHasPreview = cdd.hasPreview;
    d.cmddataCanApply = cdd.canApply;
    const SneakState sn = sneakState();
    d.sneakRunning = sneakRunning();
    d.sneakCount = sn.entries.size();
    d.sneakActiveCount = sn.activeCount;
    d.sneakInactive = sn.inactive;
    d.sneakChangedCount = sn.changedCount;
    d.sneakElapsed = sn.elapsed;
    d.sneakTotal = sn.total;
    d.sneakProgress = sn.progress;
    return d;
}
std::string ShowEngine::diagnosticsJson() const {
    const EngineDiagnostics d = diagnostics();
    // Astro v40: demoMode/physicalOutput first - diagnostics JSON outgrew
    // the 8192-byte C API test buffer, tail fields were truncated away.
    std::string out = "{\"demoMode\":true,\"physicalOutput\":false";
    out += ",\"frame\":" + std::to_string(d.frame);
    out += ",\"timeSeconds\":" + num(d.timeSeconds);
    out += ",\"frameRateHz\":40";
    out += ",\"fixtures\":" + std::to_string(d.fixtureCount);
    out += ",\"universes\":" + std::to_string(d.universeCount);
    out += ",\"attributeSlots\":" + std::to_string(d.attributeSlots);
    out += ",\"activeChannels\":" + std::to_string(d.activeChannels);
    out += ",\"cue\":" + std::to_string(d.cueNumber);
    out += ",\"grandMaster\":" + num(d.grandMaster);
    out += ",\"blackout\":" + std::string(d.blackout ? "true" : "false");
    out += ",\"director\":{\"enabled\":" + std::string(d.directorEnabled ? "true" : "false");
    out += ",\"neural\":" + std::string(d.directorNeural ? "true" : "false");
    out += ",\"intensity\":" + num(director_.intent.intensity);
    out += ",\"movement\":\"" + std::string(audio::toString(director_.intent.movement)) + "\"";
    out += ",\"spatial\":\"" + std::string(audio::toString(director_.intent.spatial)) + "\"";
    out += ",\"strobeHz\":" + num(director_.intent.strobeHz);
    out += ",\"confidence\":" + num(director_.intent.confidence);
    out += ",\"provenance\":\"" + jsonEscape(director_.intent.provenance) + "\"";
    out += ",\"safetyViolations\":[";
    for (std::size_t i = 0; i < director_.safetyViolations.size(); ++i) {
        if (i) out += ",";
        out += "\"" + jsonEscape(director_.safetyViolations[i]) + "\"";
    }
    out += "]}";
    out += ",\"cueLevel\":" + num(cueLevel_);
    out += ",\"versions\":{\"patch\":" + std::to_string(versions_.patch);
    out += ",\"programmer\":" + std::to_string(versions_.programmer);
    out += ",\"cueList\":" + std::to_string(versions_.cueList);
    out += ",\"playback\":" + std::to_string(versions_.playback);
    out += ",\"effects\":" + std::to_string(versions_.effects);
    out += ",\"master\":" + std::to_string(versions_.master);
    out += ",\"director\":" + std::to_string(versions_.director);
    out += ",\"frame\":" + std::to_string(versions_.frame);
    out += ",\"park\":" + std::to_string(versions_.park);
    out += ",\"highlight\":" + std::to_string(versions_.highlight);
    out += ",\"fxSnapshot\":" + std::to_string(versions_.fxSnapshot);
    out += ",\"sneak\":" + std::to_string(versions_.sneak);
    out += ",\"blind\":" + std::to_string(versions_.blind);
    out += ",\"alignFan\":" + std::to_string(versions_.alignFan);
    out += ",\"home\":" + std::to_string(versions_.home);
    out += ",\"clone\":" + std::to_string(versions_.clone);
    out += ",\"progdata\":" + std::to_string(versions_.progdata);
    out += ",\"attrdata\":" + std::to_string(versions_.attrdata);
    out += ",\"paldata\":" + std::to_string(versions_.paldata);
    out += ",\"macrodata\":" + std::to_string(versions_.macrodata);
    out += ",\"teachdata\":" + std::to_string(versions_.teachdata);
    out += ",\"userdata\":" + std::to_string(versions_.userdata);
    out += ",\"tcdata\":" + std::to_string(versions_.tcdata);
    out += ",\"beatdata\":" + std::to_string(versions_.beatdata);
    out += ",\"cmddata\":" + std::to_string(versions_.cmddata) + "}";
    out += ",\"effects\":" + std::to_string(d.effectCount);
    out += ",\"programmerValues\":" + std::to_string(d.programmerValues);
    out += ",\"park\":" + parkStateJson();
    out += ",\"highlight\":" + highlightStateJson();
    out += ",\"fxSnapshot\":" + fxSnapshotStateJson();
    out += ",\"sneak\":" + sneakStateJson();
    out += ",\"blind\":" + blindStateJson();
    out += ",\"alignFan\":" + alignFanStateJson();
    out += ",\"home\":" + homeStateJson();
    out += ",\"clone\":" + cloneStateJson();
    out += ",\"progdata\":" + progdataStateJson();
    out += ",\"attrdata\":" + attrdataStateJson();
    out += ",\"paldata\":" + paldataStateJson();
    out += ",\"macrodata\":" + macrodataStateJson();
    out += ",\"teachdata\":" + teachdataStateJson();
    out += ",\"userdata\":" + userdataStateJson();
    out += ",\"tcdata\":" + tcdataStateJson();
    out += ",\"beatdata\":" + beatdataStateJson();
    out += ",\"cmddata\":" + cmddataStateJson();
    out += ",\"aiSubsystems\":[";
    const auto subs = aiHooks_.subsystems();
    for (std::size_t i = 0; i < subs.size(); ++i) {
        if (i) out += ",";
        out += "\"" + subs[i] + "\"";
    }
    out += "],\"executors\":{\"assigned\":" + std::to_string(d.executorCount);
    out += ",\"active\":" + std::to_string(d.activeExecutorCount) + "}";
    out += "}";
    return out;
}
std::string ShowEngine::fixtureListJson() const {
    std::string out = "[";
    for (std::size_t i = 0; i < fixtureInfos_.size(); ++i) {
        const FixtureInfo& f = fixtureInfos_[i];
        if (i) out += ",";
        out += "{\"id\":" + std::to_string(f.id);
        out += ",\"name\":\"" + jsonEscape(f.name) + "\"";
        out += ",\"profile\":\"" + jsonEscape(f.profileId) + "\"";
        out += ",\"mode\":\"" + jsonEscape(f.modeName) + "\"";
        out += ",\"universe\":" + std::to_string(f.universe);
        out += ",\"address\":" + std::to_string(f.address);
        out += ",\"footprint\":" + std::to_string(f.footprint);
        out += ",\"attributes\":[";
        bool first = true;
        if (const core::FixtureProfile* p = project_.patch.profile(f.profileId))
            if (const core::FixtureMode* m = p->findMode(f.modeName))
                for (const auto& ch : m->channels) {
                    if (!first) out += ",";
                    first = false;
                    out += "\"" + jsonEscape(ch.attribute) + "\"";
                }
        out += "]}";
    }
    out += "]";
    return out;
}
std::string ShowEngine::cueListJson() const {
    std::string out = "[";
    const auto list = cues();
    for (std::size_t i = 0; i < list.size(); ++i) {
        const CueInfo& c = list[i];
        if (i) out += ",";
        out += "{\"number\":" + std::to_string(c.number);
        out += ",\"name\":\"" + jsonEscape(c.name) + "\"";
        out += ",\"fadeIn\":" + num(c.fadeIn);
        out += ",\"fadeOut\":" + num(c.fadeOut);
        out += ",\"delay\":" + num(c.delay);
        out += ",\"follow\":" + std::string(c.follow ? "true" : "false");
        out += ",\"followTime\":" + num(c.followTime);
        out += ",\"current\":" + std::string(c.current ? "true" : "false") + "}";
    }
    out += "]";
    return out;
}
std::string ShowEngine::groupListJson() const {
    std::string out = "[";
    const auto list = project_.patch.groups();  // sorted by id
    for (std::size_t i = 0; i < list.size(); ++i) {
        const core::Group& g = list[i];
        if (i) out += ",";
        out += "{\"id\":" + std::to_string(g.id);
        out += ",\"name\":\"" + jsonEscape(g.name) + "\"";
        out += ",\"fixtureCount\":" + std::to_string(g.fixtureIds.size());
        out += ",\"fixtureIds\":[";
        for (std::size_t j = 0; j < g.fixtureIds.size(); ++j) {
            if (j) out += ",";
            out += std::to_string(g.fixtureIds[j]);
        }
        out += "]}";
    }
    out += "]";
    return out;
}
std::string ShowEngine::presetListJson() const {
    std::string out = "[";
    const auto list = project_.console.presets.presets();
    for (std::size_t i = 0; i < list.size(); ++i) {
        const core::Preset& p = list[i];
        if (i) out += ",";
        std::size_t valueCount = 0;
        for (const auto& [fid, attrs] : p.values) {
            (void)fid;
            valueCount += attrs.size();
        }
        const char* scope = p.scope == core::PresetScope::Global ? "global"
            : p.scope == core::PresetScope::Universal ? "universal"
                                                      : "selective";
        out += "{\"id\":" + std::to_string(p.id);
        out += ",\"name\":\"" + jsonEscape(p.name) + "\"";
        out += ",\"pool\":\"" + jsonEscape(p.pool) + "\"";
        out += ",\"scope\":\"" + std::string(scope) + "\"";
        out += ",\"fixtureCount\":" + std::to_string(p.values.size());
        out += ",\"valueCount\":" + std::to_string(valueCount) + "}";
    }
    out += "]";
    return out;
}


// ---------------------------------------------------------------- UI binding
PlaybackState ShowEngine::playbackState() const {
    PlaybackState pb;
    pb.cueNumber = currentCueNumber();
    pb.cueIndex = currentCueIndex_;
    pb.cueCount = static_cast<int>(cueMetas_.size());
    if (currentCueIndex_ + 1 < static_cast<int>(cueMetas_.size()))
        pb.nextCueNumber = cueMetas_[static_cast<std::size_t>(currentCueIndex_ + 1)].number;
    const double elapsed = time_ - transitionStart_ - transitionDelay_;
    pb.inDelay = elapsed < 0;
    if (pb.inDelay) pb.transitionProgress = 0.0;
    else if (transitionFade_ > 0)
        pb.transitionProgress = clamp01(elapsed / transitionFade_);
    pb.transitionActive = pb.inDelay || pb.transitionProgress < 1.0;
    if (currentCueIndex_ >= 0 &&
        currentCueIndex_ < static_cast<int>(cueMetas_.size())) {
        const CueMeta& m = cueMetas_[static_cast<std::size_t>(currentCueIndex_)];
        pb.follow = m.follow;
        pb.followTime = m.followTime;
        if (m.follow && currentCueIndex_ + 1 < static_cast<int>(cueMetas_.size()))
            pb.followRemainingSeconds = std::max(
                0.0, transitionStart_ + m.delay + m.followTime - time_);
    }
    pb.cueLevel = cueLevel_;
    pb.grandMaster = grandMaster_;
    pb.blackout = blackout_;
    pb.timeSeconds = time_;
    pb.frame = frame_;
    return pb;
}
bool ShowEngine::slotValue(std::size_t index, SlotValue& out) const {
    if (index >= slots_.size()) return false;
    const Slot& slot = slots_[index];
    const FixtureInfo& f = fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)];
    out.fixtureId = f.id;
    out.attribute = (slot.attributeId >= 0 &&
                     slot.attributeId < static_cast<int>(attributeNames_.size()))
        ? std::string_view(attributeNames_[static_cast<std::size_t>(slot.attributeId)])
        : std::string_view{};
    out.universe = f.universe;
    out.channel = slot.channelOffset + 1;
    out.bits = slot.bits;
    out.defaultValue = slot.defaultValue;
    out.liveValue = index < liveValues_.size() ? liveValues_[index] : 0.0;
    out.effectiveValue =
        index < effectiveValues_.size() ? effectiveValues_[index] : 0.0;
    out.programmerPresent = programmerPresent_[index] != 0;
    out.programmerValue = programmerValues_[index];
    out.parkedPresent = index < parkPresent_.size() && parkPresent_[index] != 0;
    out.parkedValue = index < parkValues_.size() ? parkValues_[index] : 0.0;
    out.highlightPresent =
        index < highlightPresent_.size() && highlightPresent_[index] != 0;
    out.highlightValue =
        index < highlightValues_.size() ? highlightValues_[index] : 0.0;
    out.highlightRole =
        index < highlightRole_.size() ? highlightRole_[index] : 0;
    out.fxSnapshotPresent =
        index < fxSnapshotPresent_.size() && fxSnapshotPresent_[index] != 0;
    out.fxSnapshotValue =
        index < fxSnapshotValues_.size() ? fxSnapshotValues_[index] : 0.0;
    out.sneakPresent =
        index < sneakPresent_.size() && sneakPresent_[index] != 0;
    out.sneakFrom =
        index < sneakFromValues_.size() ? sneakFromValues_[index] : 0.0;
    out.sneakBase =
        index < sneakBaseValues_.size() ? sneakBaseValues_[index] : 0.0;
    if (out.sneakPresent) {
        const double elapsed = time_ - sneakStartTime_;
        const double delay =
            index < sneakDelays_.size() ? sneakDelays_[index] : 0.0;
        const double local = sneakDuration_ <= 0.0
            ? (elapsed >= delay ? 1.0 : 0.0)
            : (elapsed - delay) / sneakDuration_;
        out.sneakValue = clamp01(
            out.sneakFrom +
            (out.sneakBase - out.sneakFrom) *
                sneakCurveAt(sneakCurve_, local));
    } else {
        out.sneakValue = 0.0;
    }
    out.blindPresent =
        index < blindFlatPresent_.size() && blindFlatPresent_[index] != 0;
    out.blindValuePresent = index < blindFlatValuePresent_.size() &&
                            blindFlatValuePresent_[index] != 0;
    out.blindValue =
        index < blindFlatValues_.size() ? blindFlatValues_[index] : 0.0;
    out.blindBasePresent = index < blindFlatBasePresent_.size() &&
                           blindFlatBasePresent_[index] != 0;
    out.blindBaseValue = index < blindFlatBaseValues_.size()
                             ? blindFlatBaseValues_[index] : 0.0;
    out.blindConflict =
        index < blindFlatConflict_.size() && blindFlatConflict_[index] != 0;
    out.blindMergedPresent = index < blindFlatMergedPresent_.size() &&
                             blindFlatMergedPresent_[index] != 0;
    out.blindMergedValue = index < blindFlatMergedValues_.size()
                               ? blindFlatMergedValues_[index] : 0.0;
    out.alignFanPresent =
        index < alignFanFlatPresent_.size() && alignFanFlatPresent_[index] != 0;
    out.alignFanIndex =
        index < alignFanFlatIndex_.size() ? alignFanFlatIndex_[index] : -1;
    out.alignFanBasePresent = index < alignFanFlatBasePresent_.size() &&
                              alignFanFlatBasePresent_[index] != 0;
    out.alignFanBaseValue = index < alignFanFlatBaseValues_.size()
                                ? alignFanFlatBaseValues_[index] : 0.0;
    out.alignFanPreviewPresent =
        index < alignFanFlatPreviewPresent_.size() &&
        alignFanFlatPreviewPresent_[index] != 0;
    out.alignFanPreviewValue = index < alignFanFlatPreviewValues_.size()
                                   ? alignFanFlatPreviewValues_[index] : 0.0;
    out.alignFanChanged =
        index < alignFanFlatChanged_.size() && alignFanFlatChanged_[index] != 0;
    out.alignFanClamped =
        index < alignFanFlatClamped_.size() && alignFanFlatClamped_[index] != 0;
    out.alignFanStale =
        index < alignFanFlatStale_.size() && alignFanFlatStale_[index] != 0;
    out.alignFanPhasePresent =
        index < alignFanFlatPhasePresent_.size() &&
        alignFanFlatPhasePresent_[index] != 0;
    out.alignFanPhaseDeg = index < alignFanFlatPhaseValues_.size()
                               ? alignFanFlatPhaseValues_[index] : 0.0;
    out.homePresent =
        index < homeFlatPresent_.size() && homeFlatPresent_[index] != 0;
    out.homeIndex =
        index < homeFlatIndex_.size() ? homeFlatIndex_[index] : -1;
    out.homeBasePresent = index < homeFlatBasePresent_.size() &&
                          homeFlatBasePresent_[index] != 0;
    out.homeBaseValue = index < homeFlatBaseValues_.size()
                            ? homeFlatBaseValues_[index] : 0.0;
    out.homePreviewPresent = index < homeFlatPreviewPresent_.size() &&
                             homeFlatPreviewPresent_[index] != 0;
    out.homePreviewValue = index < homeFlatPreviewValues_.size()
                               ? homeFlatPreviewValues_[index] : 0.0;
    out.homeChanged =
        index < homeFlatChanged_.size() && homeFlatChanged_[index] != 0;
    out.homeStale =
        index < homeFlatStale_.size() && homeFlatStale_[index] != 0;
    out.homeRole = index < homeFlatRole_.size() ? homeFlatRole_[index] : 0;
    out.clonePresent =
        index < cloneFlatPresent_.size() && cloneFlatPresent_[index] != 0;
    out.cloneIndex =
        index < cloneFlatIndex_.size() ? cloneFlatIndex_[index] : -1;
    out.cloneBasePresent = index < cloneFlatBasePresent_.size() &&
                           cloneFlatBasePresent_[index] != 0;
    out.cloneBaseValue = index < cloneFlatBaseValues_.size()
                             ? cloneFlatBaseValues_[index] : 0.0;
    out.cloneSourceBasePresent =
        index < cloneFlatSourceBasePresent_.size() &&
        cloneFlatSourceBasePresent_[index] != 0;
    out.cloneSourceBaseValue = index < cloneFlatSourceBaseValues_.size()
                                   ? cloneFlatSourceBaseValues_[index]
                                   : 0.0;
    out.clonePreviewPresent = index < cloneFlatPreviewPresent_.size() &&
                              cloneFlatPreviewPresent_[index] != 0;
    out.clonePreviewValue = index < cloneFlatPreviewValues_.size()
                                ? cloneFlatPreviewValues_[index] : 0.0;
    out.cloneChanged =
        index < cloneFlatChanged_.size() && cloneFlatChanged_[index] != 0;
    out.cloneStale =
        index < cloneFlatStale_.size() && cloneFlatStale_[index] != 0;
    out.cloneRole =
        index < cloneFlatRole_.size() ? cloneFlatRole_[index] : 0;
    out.progdataPresent =
        index < progdataFlatPresent_.size() &&
        progdataFlatPresent_[index] != 0;
    out.progdataIndex =
        index < progdataFlatIndex_.size() ? progdataFlatIndex_[index] : -1;
    out.progdataStoredValue =
        index < progdataFlatStored_.size() ? progdataFlatStored_[index] : 0;
    out.progdataBasePresent =
        index < progdataFlatBasePresent_.size() &&
        progdataFlatBasePresent_[index] != 0;
    out.progdataBaseValue =
        index < progdataFlatBaseValues_.size()
            ? progdataFlatBaseValues_[index] : 0.0;
    out.progdataPreviewPresent =
        index < progdataFlatPreviewPresent_.size() &&
        progdataFlatPreviewPresent_[index] != 0;
    out.progdataPreviewValue =
        index < progdataFlatPreviewValues_.size()
            ? progdataFlatPreviewValues_[index] : 0.0;
    out.progdataChanged =
        index < progdataFlatChanged_.size() &&
        progdataFlatChanged_[index] != 0;
    out.progdataStale =
        index < progdataFlatStale_.size() && progdataFlatStale_[index] != 0;
    out.progdataRole =
        index < progdataFlatRole_.size() ? progdataFlatRole_[index] : 0;
    out.attrdataPresent =
        index < attrdataFlatPresent_.size() &&
        attrdataFlatPresent_[index] != 0;
    out.attrdataIndex =
        index < attrdataFlatIndex_.size() ? attrdataFlatIndex_[index] : -1;
    out.attrdataBasePresent =
        index < attrdataFlatBasePresent_.size() &&
        attrdataFlatBasePresent_[index] != 0;
    out.attrdataBaseValue =
        index < attrdataFlatBaseValues_.size()
            ? attrdataFlatBaseValues_[index] : 0.0;
    out.attrdataPreviewPresent =
        index < attrdataFlatPreviewPresent_.size() &&
        attrdataFlatPreviewPresent_[index] != 0;
    out.attrdataPreviewValue =
        index < attrdataFlatPreviewValues_.size()
            ? attrdataFlatPreviewValues_[index] : 0.0;
    out.attrdataChanged =
        index < attrdataFlatChanged_.size() &&
        attrdataFlatChanged_[index] != 0;
    out.attrdataStale =
        index < attrdataFlatStale_.size() && attrdataFlatStale_[index] != 0;
    out.attrdataRole =
        index < attrdataFlatRole_.size() ? attrdataFlatRole_[index] : 0;
    out.paldataPresent =
        index < paldataFlatPresent_.size() &&
        paldataFlatPresent_[index] != 0;
    out.paldataIndex =
        index < paldataFlatIndex_.size() ? paldataFlatIndex_[index] : -1;
    out.paldataPosition =
        index < paldataFlatPositions_.size()
            ? paldataFlatPositions_[index] : 0.0;
    out.paldataBasePresent =
        index < paldataFlatBasePresent_.size() &&
        paldataFlatBasePresent_[index] != 0;
    out.paldataBaseValue =
        index < paldataFlatBaseValues_.size()
            ? paldataFlatBaseValues_[index] : 0.0;
    out.paldataPreviewPresent =
        index < paldataFlatPreviewPresent_.size() &&
        paldataFlatPreviewPresent_[index] != 0;
    out.paldataPreviewValue =
        index < paldataFlatPreviewValues_.size()
            ? paldataFlatPreviewValues_[index] : 0.0;
    out.paldataChanged =
        index < paldataFlatChanged_.size() &&
        paldataFlatChanged_[index] != 0;
    out.paldataStale =
        index < paldataFlatStale_.size() && paldataFlatStale_[index] != 0;
    out.paldataRole =
        index < paldataFlatRole_.size() ? paldataFlatRole_[index] : 0;
    return true;
}
bool ShowEngine::fixtureAttributeValue(int fixtureId, const std::string& attribute,
                                       SlotValue& out) const {
    const int s = slotIndex(fixtureId, attribute);
    return s >= 0 && slotValue(static_cast<std::size_t>(s), out);
}
int ShowEngine::universeSnapshot(int universe, std::uint8_t* requested512,
                                 std::uint8_t* effective512) const {
    for (const auto& u : currentView_.universes) {
        if (u.universe != universe) continue;
        if (requested512)
            std::copy(u.requested.begin(), u.requested.end(), requested512);
        if (effective512)
            std::copy(u.effective.begin(), u.effective.end(), effective512);
        return core::kChannelsPerUniverse;
    }
    return 0;
}
std::string ShowEngine::liveStateJson() const {
    const PlaybackState pb = playbackState();
    std::string out = "{\"demoMode\":true,\"physicalOutput\":false";
    out += ",\"frame\":" + std::to_string(frame_);
    out += ",\"timeSeconds\":" + num(time_);
    out += ",\"versions\":{\"patch\":" + std::to_string(versions_.patch);
    out += ",\"programmer\":" + std::to_string(versions_.programmer);
    out += ",\"cueList\":" + std::to_string(versions_.cueList);
    out += ",\"playback\":" + std::to_string(versions_.playback);
    out += ",\"effects\":" + std::to_string(versions_.effects);
    out += ",\"master\":" + std::to_string(versions_.master);
    out += ",\"director\":" + std::to_string(versions_.director);
    out += ",\"frame\":" + std::to_string(versions_.frame);
    out += ",\"park\":" + std::to_string(versions_.park);
    out += ",\"highlight\":" + std::to_string(versions_.highlight);
    out += ",\"fxSnapshot\":" + std::to_string(versions_.fxSnapshot);
    out += ",\"sneak\":" + std::to_string(versions_.sneak);
    out += ",\"blind\":" + std::to_string(versions_.blind);
    out += ",\"alignFan\":" + std::to_string(versions_.alignFan);
    out += ",\"home\":" + std::to_string(versions_.home);
    out += ",\"clone\":" + std::to_string(versions_.clone);
    out += ",\"progdata\":" + std::to_string(versions_.progdata);
    out += ",\"attrdata\":" + std::to_string(versions_.attrdata);
    out += ",\"paldata\":" + std::to_string(versions_.paldata);
    out += ",\"macrodata\":" + std::to_string(versions_.macrodata);
    out += ",\"teachdata\":" + std::to_string(versions_.teachdata);
    out += ",\"userdata\":" + std::to_string(versions_.userdata);
    out += ",\"tcdata\":" + std::to_string(versions_.tcdata);
    out += ",\"beatdata\":" + std::to_string(versions_.beatdata);
    out += ",\"cmddata\":" + std::to_string(versions_.cmddata) + "}";
    out += ",\"playback\":{\"cue\":" + std::to_string(pb.cueNumber);
    out += ",\"cueIndex\":" + std::to_string(pb.cueIndex);
    out += ",\"cueCount\":" + std::to_string(pb.cueCount);
    out += ",\"nextCue\":" + std::to_string(pb.nextCueNumber);
    out += ",\"transitionProgress\":" + num(pb.transitionProgress);
    out += ",\"transitionActive\":" + std::string(pb.transitionActive ? "true" : "false");
    out += ",\"inDelay\":" + std::string(pb.inDelay ? "true" : "false");
    out += ",\"follow\":" + std::string(pb.follow ? "true" : "false");
    out += ",\"followTime\":" + num(pb.followTime);
    out += ",\"followRemaining\":" + num(pb.followRemainingSeconds);
    out += ",\"cueLevel\":" + num(pb.cueLevel) + "}";
    out += ",\"master\":{\"grandMaster\":" + num(grandMaster_);
    out += ",\"blackout\":" + std::string(blackout_ ? "true" : "false") + "}";
    out += ",\"cues\":" + cueListJson();
    out += ",\"executors\":[";
    const auto executorSnapshots = executorViews();
    for (std::size_t i = 0; i < executorSnapshots.size(); ++i) {
        if (i) out += ",";
        const playback2::ExecutorView& view = executorSnapshots[i];
        const char* state = "off";
        switch (view.state) {
            case playback2::ExecState::Off: state = "off"; break;
            case playback2::ExecState::FadingIn: state = "fadingIn"; break;
            case playback2::ExecState::Active: state = "active"; break;
            case playback2::ExecState::Paused: state = "paused"; break;
            case playback2::ExecState::Releasing: state = "releasing"; break;
        }
        out += "{\"page\":" + std::to_string(view.config.id.page);
        out += ",\"slot\":" + std::to_string(view.config.id.slot);
        out += ",\"name\":\"" + jsonEscape(view.config.name) + "\"";
        out += ",\"sequenceId\":" + std::to_string(view.config.sequenceId);
        out += ",\"priority\":" + std::to_string(view.config.priority);
        out += ",\"state\":\"" + std::string(state) + "\"";
        out += ",\"fader\":" + num(view.fader);
        out += ",\"level\":" + num(view.level);
        out += ",\"currentCue\":" + num(view.currentCue);
        out += ",\"nextCue\":" + num(view.nextCue);
        out += ",\"flash\":" + std::string(view.flash ? "true" : "false");
        out += ",\"swap\":" + std::string(view.swap ? "true" : "false");
        out += ",\"chaseRunning\":" +
               std::string(view.chaseRunning ? "true" : "false");
        out += ",\"paused\":" + std::string(view.paused ? "true" : "false") + "}";
    }
    out += "]";
    out += ",\"park\":" + parkStateJson();
    out += ",\"highlight\":" + highlightStateJson();
    out += ",\"fxSnapshot\":" + fxSnapshotStateJson();
    out += ",\"sneak\":" + sneakStateJson();
    out += ",\"blind\":" + blindStateJson();
    out += ",\"alignFan\":" + alignFanStateJson();
    out += ",\"home\":" + homeStateJson();
    out += ",\"clone\":" + cloneStateJson();
    out += ",\"progdata\":" + progdataStateJson();
    out += ",\"attrdata\":" + attrdataStateJson();
    out += ",\"paldata\":" + paldataStateJson();
    out += ",\"macrodata\":" + macrodataStateJson();
    out += ",\"teachdata\":" + teachdataStateJson();
    out += ",\"userdata\":" + userdataStateJson();
    out += ",\"tcdata\":" + tcdataStateJson();
    out += ",\"beatdata\":" + beatdataStateJson();
    out += ",\"cmddata\":" + cmddataStateJson();
    out += ",\"fixtures\":" + fixtureListJson();
    out += ",\"programmer\":[";
    bool first = true;
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (!programmerPresent_[i]) continue;
        SlotValue sv;
        if (!slotValue(i, sv)) continue;
        if (!first) out += ",";
        first = false;
        out += "{\"fixture\":" + std::to_string(sv.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(std::string(sv.attribute)) + "\"";
        out += ",\"value\":" + num(sv.programmerValue) + "}";
    }
    out += "],\"slots\":[";
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        SlotValue sv;
        if (!slotValue(i, sv)) continue;
        if (i) out += ",";
        out += "{\"fixture\":" + std::to_string(sv.fixtureId);
        out += ",\"attribute\":\"" + jsonEscape(std::string(sv.attribute)) + "\"";
        out += ",\"universe\":" + std::to_string(sv.universe);
        out += ",\"channel\":" + std::to_string(sv.channel);
        out += ",\"bits\":" + std::to_string(sv.bits);
        out += ",\"live\":" + num(sv.liveValue);
        out += ",\"effective\":" + num(sv.effectiveValue);
        out += ",\"programmer\":" +
               std::string(sv.programmerPresent ? "true" : "false");
        out += ",\"parked\":" +
               std::string(sv.parkedPresent ? "true" : "false");
        out += ",\"highlight\":" +
               std::string(sv.highlightPresent ? "true" : "false");
        out += ",\"highlightRole\":" + std::to_string(sv.highlightRole);
        out += ",\"fxSnapshot\":" +
               std::string(sv.fxSnapshotPresent ? "true" : "false");
        out += ",\"sneak\":" +
               std::string(sv.sneakPresent ? "true" : "false");
        out += ",\"blind\":" +
               std::string(sv.blindPresent ? "true" : "false");
        out += ",\"blindConflict\":" +
               std::string(sv.blindConflict ? "true" : "false");
        out += ",\"alignFan\":" +
               std::string(sv.alignFanPresent ? "true" : "false");
        out += ",\"alignFanChanged\":" +
               std::string(sv.alignFanChanged ? "true" : "false");
        out += ",\"alignFanStale\":" +
               std::string(sv.alignFanStale ? "true" : "false");
        out += ",\"home\":" +
               std::string(sv.homePresent ? "true" : "false");
        out += ",\"homeChanged\":" +
               std::string(sv.homeChanged ? "true" : "false");
        out += ",\"homeStale\":" +
               std::string(sv.homeStale ? "true" : "false");
        out += ",\"clone\":" +
               std::string(sv.clonePresent ? "true" : "false");
        out += ",\"cloneChanged\":" +
               std::string(sv.cloneChanged ? "true" : "false");
        out += ",\"cloneStale\":" +
               std::string(sv.cloneStale ? "true" : "false");
        out += ",\"progdata\":" +
               std::string(sv.progdataPresent ? "true" : "false");
        out += ",\"progdataChanged\":" +
               std::string(sv.progdataChanged ? "true" : "false");
        out += ",\"progdataStale\":" +
               std::string(sv.progdataStale ? "true" : "false");
        out += ",\"attrdata\":" +
               std::string(sv.attrdataPresent ? "true" : "false");
        out += ",\"attrdataChanged\":" +
               std::string(sv.attrdataChanged ? "true" : "false");
        out += ",\"attrdataStale\":" +
               std::string(sv.attrdataStale ? "true" : "false");
        out += ",\"paldata\":" +
               std::string(sv.paldataPresent ? "true" : "false");
        out += ",\"paldataChanged\":" +
               std::string(sv.paldataChanged ? "true" : "false");
        out += ",\"paldataStale\":" +
               std::string(sv.paldataStale ? "true" : "false") + "}";
    }
    out += "],\"universes\":[";
    for (std::size_t i = 0; i < currentView_.universes.size(); ++i) {
        const UniverseFrame& u = currentView_.universes[i];
        int active = 0, peak = 0;
        for (auto v : u.effective) { if (v) ++active; peak = std::max(peak, int(v)); }
        if (i) out += ",";
        out += "{\"universe\":" + std::to_string(u.universe);
        out += ",\"activeChannels\":" + std::to_string(active);
        out += ",\"peak\":" + std::to_string(peak) + "}";
    }
    out += "]}";
    return out;
}

// ---------------------------------------------------------------- AI hooks
std::vector<std::string> ShowEngine::validateAiIntent(const AiIntent& in) const {
    std::vector<std::string> errors;
    auto needFixture = [&](const char* key = "fixture") {
        const int fid = static_cast<int>(in.param(key, -1));
        if (!in.hasParam(key) || fixtureIndex(fid) < 0)
            errors.push_back("unknown fixture id " + std::to_string(fid));
        return fid;
    };
    auto range = [&](const char* key, double lo, double hi) {
        if (in.hasParam(key) && (in.param(key) < lo || in.param(key) > hi))
            errors.push_back(std::string(key) + " out of range [" + num(lo) + "," +
                             num(hi) + "]: " + num(in.param(key)));
    };

    if (in.subsystem == kSubsystemProgrammer) {
        if (in.action == "set" || in.action == "release") {
            const int fid = needFixture();
            const std::string attr = in.textParam("attribute");
            if (attr.empty() || slotIndex(fid, attr) < 0)
                errors.push_back("fixture " + std::to_string(fid) +
                                 " has no attribute '" + attr + "'");
            range("value", 0.0, 1.0);
        } else if (in.action != "clear") {
            errors.push_back("unknown programmer action '" + in.action + "'");
        }
    } else if (in.subsystem == kSubsystemCues) {
        if (in.action == "goto") {
            const int n = static_cast<int>(in.param("cue", -1));
            bool found = false;
            for (const auto& m : cueMetas_) if (m.number == n) found = true;
            if (!found) errors.push_back("no cue " + std::to_string(n));
        } else if (in.action == "store") {
            if (in.param("cue", 0) <= 0) errors.push_back("cue number must be > 0");
            range("fade", 0.0, 120.0);
        } else if (in.action != "go" && in.action != "back" && in.action != "release") {
            errors.push_back("unknown cues action '" + in.action + "'");
        }
    } else if (in.subsystem == kSubsystemEffects) {
        if (in.action == "add" || in.action == "update") {
            if (in.param("id", 0) <= 0) errors.push_back("effect id must be > 0");
            const bool exists =
                effects_.effect(static_cast<int>(in.param("id", 0))) != nullptr;
            if (in.action == "add" && exists)
                errors.push_back("effect id already in use");
            if (in.action == "update" && !exists)
                errors.push_back("no effect " +
                                 std::to_string(static_cast<int>(in.param("id", 0))));
            const std::string attr = in.textParam("attribute", "DIMMER");
            const std::string explicitIds = in.textParam("fixtures");
            if (!explicitIds.empty()) {
                // Explicit selection: strict, never silently drop a
                // fixture the operator picked (unknown / no attribute
                // rejects the whole intent).
                std::vector<int> ids;
                if (!parseFixtureIds(explicitIds, ids))
                    errors.push_back("malformed fixtures list '" + explicitIds + "'");
                else
                    for (int fid : ids)
                        if (slotIndex(fid, attr) < 0)
                            errors.push_back("fixture " + std::to_string(fid) +
                                             " has no attribute '" + attr + "'");
            } else {
                const int first = static_cast<int>(in.param("firstFixture", -1));
                const int last = static_cast<int>(in.param("lastFixture", first));
                bool any = false;
                for (int fid = first; fid <= last; ++fid)
                    if (slotIndex(fid, attr) >= 0) any = true;
                if (!any) errors.push_back("no fixture in range has attribute '" + attr + "'");
            }
            bool okWave = true;
            (void)waveformFromName(in.textParam("waveform", "SINE"), okWave);
            if (!okWave) errors.push_back("unknown waveform '" +
                                          in.textParam("waveform") + "'");
            range("speed", -10.0, 10.0); range("amplitude", 0.0, 1.0);
            range("offset", 0.0, 1.0); range("phaseSpread", -4.0, 4.0);
            range("phaseOffset", -4.0, 4.0); range("pulseWidth", 0.01, 0.99);
            range("running", 0.0, 1.0);
        } else if (in.action == "remove" || in.action == "set_running") {
            if (!effects_.effect(static_cast<int>(in.param("id", -1))))
                errors.push_back("no effect " + std::to_string(static_cast<int>(in.param("id", -1))));
        } else {
            errors.push_back("unknown effects action '" + in.action + "'");
        }
    } else if (in.subsystem == kSubsystemPatch) {
        if (in.action == "patch") {
            const std::string profile = in.textParam("profile");
            const std::string mode = in.textParam("mode");
            const core::FixtureProfile* p = project_.patch.profile(profile);
            if (!p) errors.push_back("unknown profile '" + profile + "'");
            else if (!p->findMode(mode)) errors.push_back("profile '" + profile +
                                                          "' has no mode '" + mode + "'");
            if (in.param("fixture", 0) <= 0) errors.push_back("fixture id must be > 0");
            if (fixtureIndex(static_cast<int>(in.param("fixture", 0))) >= 0)
                errors.push_back("fixture id already patched");
            range("universe", 1, 64); range("address", 1, 512);
            if (errors.empty()) {  // collision check on a trial copy
                core::PatchManager trial = project_.patch;
                auto r = trial.patch({static_cast<int>(in.param("fixture")),
                                      in.textParam("name", "AI fixture"), profile, mode,
                                      static_cast<int>(in.param("universe", 1)),
                                      static_cast<int>(in.param("address", 1))});
                if (!r.ok) errors.push_back(r.error);
            }
        } else if (in.action == "unpatch") {
            needFixture();
        } else if (in.action == "move") {
            const int fid = needFixture();
            range("universe", 1, 64); range("address", 1, 512);
            if (errors.empty()) {
                core::PatchManager trial = project_.patch;
                auto r = trial.move(fid, static_cast<int>(in.param("universe", 1)),
                                    static_cast<int>(in.param("address", 1)));
                if (!r.ok) errors.push_back(r.error);
            }
        } else {
            errors.push_back("unknown patch action '" + in.action + "'");
        }
    } else if (in.subsystem == kSubsystemStage) {
        if (in.action == "move") {
            needFixture();
            range("x", -30, 30); range("y", 0, 20); range("z", -30, 30);
            range("rotation", -360, 360);
        } else errors.push_back("unknown stage action '" + in.action + "'");
    } else if (in.subsystem == kSubsystemLedWall) {
        if (in.action == "configure") {
            range("width", 16, 7680); range("height", 16, 4320);
            range("brightness", 0.0, 1.0);
        } else errors.push_back("unknown ledwall action '" + in.action + "'");
    } else if (in.subsystem == kSubsystemAudio) {
        if (in.action == "set") {
            range("bpm", 20, 300); range("energy", 0, 1); range("bass", 0, 1);
            range("section", 0, 5); range("confidence", 0, 1);
        } else errors.push_back("unknown audio action '" + in.action + "'");
    } else if (in.subsystem == kSubsystemDirector) {
        if (in.action == "simulate") {
            range("bpm", 20, 300); range("energy", 0, 1); range("bass", 0, 1);
            range("section", 0, 5);
            if (in.param("neural", 0) != 0 && !mlp_.loaded())
                errors.push_back("neural model not loaded; rule director available");
        } else if (in.action != "set_enabled") {
            errors.push_back("unknown director action '" + in.action + "'");
        }
    } else {
        errors.push_back("unknown subsystem '" + in.subsystem + "'");
    }
    return errors;
}

std::function<void()> ShowEngine::applyAiIntentDirect(const AiIntent& in,
                                                      std::vector<std::string>* errors) {
    auto validation = validateAiIntent(in);
    if (!validation.empty()) {
        if (errors) *errors = validation;
        return {};
    }
    // Each branch captures the exact prior subsystem state for rollback.
    if (in.subsystem == kSubsystemProgrammer) {
        auto prior = project_.console.programmer;
        if (in.action == "set")
            setProgrammerAttribute(static_cast<int>(in.param("fixture")),
                                   in.textParam("attribute"), in.param("value", 0.0));
        else if (in.action == "release")
            releaseProgrammerAttribute(static_cast<int>(in.param("fixture")),
                                       in.textParam("attribute"));
        else if (in.action == "clear") clearProgrammer();
        return [this, prior] {
            project_.console.programmer = prior;
            rebuild();
        };
    }
    if (in.subsystem == kSubsystemCues) {
        auto priorSeq = activeSequence() ? *activeSequence() : core::Sequence{};
        const int priorIndex = currentCueIndex_;
        const double priorStart = transitionStart_, priorFade = transitionFade_,
                     priorDelay = transitionDelay_;
        auto priorFrom = cueFromValues_;
        auto priorFromPresent = cueFromPresent_;
        if (in.action == "go") go();
        else if (in.action == "back") back();
        else if (in.action == "goto") gotoCue(static_cast<int>(in.param("cue")));
        else if (in.action == "release") releaseCues();
        else if (in.action == "store")
            storeCueFromProgrammer(static_cast<int>(in.param("cue")),
                                   in.textParam("name", "AI cue"), in.param("fade", 1.0));
        return [this, priorSeq, priorIndex, priorStart, priorFade, priorDelay,
                priorFrom, priorFromPresent] {
            activeSequenceRef() = priorSeq;
            rebuild();
            currentCueIndex_ = priorIndex;
            transitionStart_ = priorStart; transitionFade_ = priorFade;
            transitionDelay_ = priorDelay;
            if (priorFrom.size() == cueFromValues_.size()) {
                cueFromValues_ = priorFrom; cueFromPresent_ = priorFromPresent;
            }
            renderFrame();
        };
    }
    if (in.subsystem == kSubsystemEffects) {
        auto priorShadow = effectShadow_;
        if (in.action == "add" || in.action == "update") {
            core::EffectInstance fx;
            fx.id = static_cast<int>(in.param("id"));
            fx.name = in.textParam("name", "AI effect");
            fx.attribute = upper(in.textParam("attribute", "DIMMER"));
            const std::string explicitIds = in.textParam("fixtures");
            if (!explicitIds.empty()) {
                parseFixtureIds(explicitIds, fx.fixtureIds);  // validated
            } else {
                const int first = static_cast<int>(in.param("firstFixture"));
                const int last = static_cast<int>(in.param("lastFixture", first));
                for (int fid = first; fid <= last; ++fid)
                    if (slotIndex(fid, fx.attribute) >= 0) fx.fixtureIds.push_back(fid);
            }
            bool ok = true;
            fx.phaser.waveform = waveformFromName(in.textParam("waveform", "SINE"), ok);
            fx.phaser.speedHz = in.param("speed", 1.0);
            fx.phaser.amplitude = in.param("amplitude", 0.5);
            fx.phaser.offset = in.param("offset", 0.5);
            fx.phaser.phaseSpread = in.param("phaseSpread", 1.0);
            fx.phaser.phaseOffset = in.param("phaseOffset", 0.0);
            fx.phaser.pulseWidth = in.param("pulseWidth", 0.5);
            fx.running = in.param("running", 1.0) != 0.0;
            if (in.action == "add") addEffect(std::move(fx));
            else updateEffect(std::move(fx));
        } else if (in.action == "remove") {
            removeEffect(static_cast<int>(in.param("id")));
        } else if (in.action == "set_running") {
            setEffectRunning(static_cast<int>(in.param("id")), in.param("running", 1) != 0);
        }
        return [this, priorShadow] {
            effects_.clear();
            effectShadow_ = priorShadow;
            for (const auto& e : effectShadow_) effects_.addEffect(e);
            rebuildEffectsFromShadow();
        };
    }
    if (in.subsystem == kSubsystemPatch) {
        auto priorPatch = project_.patch;
        auto priorStage = stagePositions_;
        if (in.action == "patch")
            patchFixture({static_cast<int>(in.param("fixture")),
                          in.textParam("name", "AI fixture"), in.textParam("profile"),
                          in.textParam("mode"), static_cast<int>(in.param("universe", 1)),
                          static_cast<int>(in.param("address", 1))});
        else if (in.action == "unpatch")
            unpatchFixture(static_cast<int>(in.param("fixture")));
        else if (in.action == "move")
            moveFixture(static_cast<int>(in.param("fixture")),
                        static_cast<int>(in.param("universe", 1)),
                        static_cast<int>(in.param("address", 1)));
        return [this, priorPatch, priorStage] {
            project_.patch = priorPatch;
            stagePositions_ = priorStage;
            rebuild();
        };
    }
    if (in.subsystem == kSubsystemStage) {
        auto priorStage = stagePositions_;
        const int fid = static_cast<int>(in.param("fixture"));
        StagePosition pos = fixturePosition(fid).value_or(StagePosition{});
        if (in.hasParam("x")) pos.x = in.param("x");
        if (in.hasParam("y")) pos.y = in.param("y");
        if (in.hasParam("z")) pos.z = in.param("z");
        if (in.hasParam("rotation")) pos.rotationDeg = in.param("rotation");
        setFixturePosition(fid, pos);
        return [this, priorStage] { stagePositions_ = priorStage; };
    }
    if (in.subsystem == kSubsystemLedWall) {
        auto prior = ledWall_;
        if (in.hasParam("width")) ledWall_.widthPx = static_cast<int>(in.param("width"));
        if (in.hasParam("height")) ledWall_.heightPx = static_cast<int>(in.param("height"));
        if (in.hasParam("brightness")) ledWall_.brightness = clamp01(in.param("brightness"));
        if (!in.textParam("content").empty()) ledWall_.content = in.textParam("content");
        return [this, prior] { ledWall_ = prior; };
    }
    if (in.subsystem == kSubsystemAudio) {
        auto prior = audio_;
        AudioState next = audio_;
        if (in.hasParam("bpm")) next.bpm = in.param("bpm");
        if (in.hasParam("energy")) next.energy = in.param("energy");
        if (in.hasParam("bass")) next.bassRatio = in.param("bass");
        if (in.hasParam("section"))
            next.section = sectionFromIndex(static_cast<int>(in.param("section")));
        if (in.hasParam("confidence")) next.sectionConfidence = in.param("confidence");
        if (in.hasParam("silence")) next.silence = in.param("silence") != 0;
        setAudioState(next);
        return [this, prior] { audio_ = prior; };
    }
    if (in.subsystem == kSubsystemDirector) {
        auto priorDirector = director_;
        auto priorAudio = audio_;
        if (in.action == "simulate") {
            AudioState next = audio_;
            if (in.hasParam("bpm")) next.bpm = in.param("bpm");
            if (in.hasParam("energy")) next.energy = in.param("energy");
            if (in.hasParam("bass")) next.bassRatio = in.param("bass");
            if (in.hasParam("section"))
                next.section = sectionFromIndex(static_cast<int>(in.param("section")));
            if (in.hasParam("silence")) next.silence = in.param("silence") != 0;
            directorSimulate(next, in.param("neural", 0) != 0);
        } else if (in.action == "set_enabled") {
            setDirectorEnabled(in.param("enabled", 1) != 0);
        }
        return [this, priorDirector, priorAudio] {
            director_ = priorDirector;
            audio_ = priorAudio;
        };
    }
    if (errors) errors->push_back("unknown subsystem '" + in.subsystem + "'");
    return {};
}

AiPreview ShowEngine::previewAiIntent(const AiIntent& in) const {
    // Real preview: clone the engine, apply there, settle fades, diff DMX.
    ShowEngine clone = *this;
    std::vector<std::string> errors;
    auto rollback = clone.applyAiIntentDirect(in, &errors);
    AiPreview preview;
    if (!errors.empty()) {
        preview.summary = "preview failed: " + errors.front();
        return preview;
    }
    clone.advance(5.0);  // settle cue fades / follow for a stable diff
    const OwnedFrame before = copyFrame();
    const OwnedFrame after = clone.copyFrame();
    int changed = 0, maxDelta = 0;
    std::string examples;
    std::map<int, const UniverseFrame*> beforeByUniverse, afterByUniverse;
    for (const auto& u : before.universes) beforeByUniverse[u.universe] = &u;
    for (const auto& u : after.universes) afterByUniverse[u.universe] = &u;
    std::map<int, bool> allUniverses;
    for (auto& [u, _] : beforeByUniverse) allUniverses[u] = true;
    for (auto& [u, _] : afterByUniverse) allUniverses[u] = true;
    for (auto& [universe, _] : allUniverses) {
        for (int ch = 1; ch <= core::kChannelsPerUniverse; ++ch) {
            const int b = before.channel(universe, ch);
            const int a = after.channel(universe, ch);
            if (a != b) {
                ++changed;
                maxDelta = std::max(maxDelta, std::abs(a - b));
                if (changed <= 3) {
                    if (!examples.empty()) examples += ", ";
                    examples += "U" + std::to_string(universe) + " ch" + std::to_string(ch) +
                                " " + std::to_string(b) + "->" + std::to_string(a);
                }
            }
        }
    }
    preview.changedChannels = changed;
    preview.maxChannelDelta = maxDelta;
    preview.summary = in.subsystem + "." + in.action + " would change " +
        std::to_string(changed) + " DMX channel(s), max delta " +
        std::to_string(maxDelta) + (examples.empty() ? "" : " (e.g. " + examples + ")") +
        "; live state untouched";
    return preview;
}

std::string ShowEngine::aiSnapshotJson(const std::string& subsystem) const {
    if (subsystem == kSubsystemProgrammer) {
        std::string out = "{\"values\":{";
        bool first = true;
        for (const auto& [fid, attrs] : project_.console.programmer.values())
            for (const auto& [attr, v] : attrs) {
                if (!first) out += ",";
                first = false;
                out += "\"" + std::to_string(fid) + "." + attr + "\":" + num(v);
            }
        out += "},\"selection\":[";
        const auto& sel = project_.console.programmer.selection();
        for (std::size_t i = 0; i < sel.size(); ++i) {
            if (i) out += ",";
            out += std::to_string(sel[i]);
        }
        return out + "]}";
    }
    if (subsystem == kSubsystemCues)
        return "{\"current\":" + std::to_string(currentCueNumber()) +
               ",\"cueLevel\":" + num(cueLevel_) + ",\"cues\":" + cueListJson() + "}";
    if (subsystem == kSubsystemEffects) {
        std::string out = "{\"effects\":[";
        for (std::size_t i = 0; i < effectShadow_.size(); ++i) {
            const auto& e = effectShadow_[i];
            if (i) out += ",";
            out += "{\"id\":" + std::to_string(e.id) + ",\"name\":\"" + jsonEscape(e.name) +
                   "\",\"attribute\":\"" + e.attribute + "\",\"running\":" +
                   (e.running ? "true" : "false") + ",\"fixtures\":" +
                   std::to_string(e.fixtureIds.size()) + ",\"fixtureIds\":[";
            for (std::size_t j = 0; j < e.fixtureIds.size(); ++j) {
                if (j) out += ",";
                out += std::to_string(e.fixtureIds[j]);
            }
            out += "],\"waveform\":\"" + std::string(waveformName(e.phaser.waveform)) +
                   "\",\"speedHz\":" + num(e.phaser.speedHz) +
                   ",\"amplitude\":" + num(e.phaser.amplitude) +
                   ",\"offset\":" + num(e.phaser.offset) +
                   ",\"phaseSpread\":" + num(e.phaser.phaseSpread) +
                   ",\"phaseOffset\":" + num(e.phaser.phaseOffset) +
                   ",\"pulseWidth\":" + num(e.phaser.pulseWidth) + "}";
        }
        return out + "]}";
    }
    if (subsystem == kSubsystemPatch)
        return "{\"fixtures\":" + fixtureListJson() + "}";
    if (subsystem == kSubsystemStage) {
        std::string out = "{\"positions\":{";
        bool first = true;
        for (const auto& [fid, pos] : stagePositions_) {
            if (!first) out += ",";
            first = false;
            out += "\"" + std::to_string(fid) + "\":{\"x\":" + num(pos.x) +
                   ",\"y\":" + num(pos.y) + ",\"z\":" + num(pos.z) +
                   ",\"rotation\":" + num(pos.rotationDeg) + "}";
        }
        return out + "}}";
    }
    if (subsystem == kSubsystemLedWall)
        return "{\"widthPx\":" + std::to_string(ledWall_.widthPx) +
               ",\"heightPx\":" + std::to_string(ledWall_.heightPx) +
               ",\"brightness\":" + num(ledWall_.brightness) +
               ",\"content\":\"" + jsonEscape(ledWall_.content) + "\"}";
    if (subsystem == kSubsystemAudio)
        return "{\"bpm\":" + num(audio_.bpm) + ",\"energy\":" + num(audio_.energy) +
               ",\"bassRatio\":" + num(audio_.bassRatio) + ",\"section\":\"" +
               std::string(audio::toString(audio_.section)) +
               "\",\"silence\":" + (audio_.silence ? "true" : "false") + "}";
    if (subsystem == kSubsystemDirector) {
        std::string out = "{\"enabled\":" + std::string(director_.enabled ? "true" : "false");
        out += ",\"neural\":" + std::string(director_.neuralUsed ? "true" : "false");
        out += ",\"neuralModelLoaded\":" + std::string(mlp_.loaded() ? "true" : "false");
        out += ",\"intensity\":" + num(director_.intent.intensity);
        out += ",\"movement\":\"" + std::string(audio::toString(director_.intent.movement)) + "\"";
        out += ",\"spatial\":\"" + std::string(audio::toString(director_.intent.spatial)) + "\"";
        out += ",\"palette\":[";
        for (std::size_t i = 0; i < director_.intent.palette.size(); ++i) {
            const auto& c = director_.intent.palette[i];
            if (i) out += ",";
            out += "[" + num(c.r) + "," + num(c.g) + "," + num(c.b) + "]";
        }
        out += "],\"provenance\":\"" + jsonEscape(director_.intent.provenance) + "\"}";
        return out;
    }
    return "{}";
}

void ShowEngine::registerAiHooks() {
    const struct { const char* name; const char* description; } kHooks[] = {
        {kSubsystemProgrammer, "Programmer LTP override values (set/release/clear)"},
        {kSubsystemCues, "Cue playback and storage (go/back/goto/release/store)"},
        {kSubsystemEffects, "Phaser effects (add/update/remove/set_running)"},
        {kSubsystemPatch, "Fixture patch (patch/unpatch/move), collision-validated"},
        {kSubsystemStage, "Fixture stage positions (move)"},
        {kSubsystemLedWall, "LED wall configuration (configure)"},
        {kSubsystemAudio, "Simulated audio analysis state (set bpm/energy/section)"},
        {kSubsystemDirector, "Neural Director intent (simulate/set_enabled), safety-guarded"},
    };
    for (const auto& h : kHooks) {
        const std::string name = h.name;
        AiHookRegistry::Hook hook;
        hook.description = h.description;
        hook.snapshot = [this, name] { return aiSnapshotJson(name); };
        hook.validate = [this](const AiIntent& in) { return validateAiIntent(in); };
        hook.preview = [this](const AiIntent& in) { return previewAiIntent(in); };
        hook.apply = [this](const AiIntent& in) {
            std::vector<std::string> errors;
            return applyAiIntentDirect(in, &errors);
        };
        aiHooks_.registerHook(name, std::move(hook));
    }
}

} // namespace lumen::engine
