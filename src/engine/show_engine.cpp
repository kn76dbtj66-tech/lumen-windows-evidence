#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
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
        case ChangeDomain::None: return;
    }
    if (changeCallback_)
        changeCallback_(static_cast<std::uint32_t>(domain), versions_);
}

// ---------------------------------------------------------------- lifecycle
ShowEngine::ShowEngine() : mlpInput_(ai::kDirectorInputDim, 0.0) {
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
    effects_ = o.effects_;
    effectShadow_ = o.effectShadow_;
    dmxMirror_ = o.dmxMirror_;
    mlp_ = o.mlp_;
    ruleDirector_ = o.ruleDirector_;
    safety_ = o.safety_;
    profiles_ = o.profiles_;
    time_ = o.time_; frame_ = o.frame_;
    grandMaster_ = o.grandMaster_; blackout_ = o.blackout_;
    cueLevel_ = o.cueLevel_;
    currentCueIndex_ = o.currentCueIndex_;
    transitionStart_ = o.transitionStart_;
    transitionFade_ = o.transitionFade_;
    transitionDelay_ = o.transitionDelay_;
    audio_ = o.audio_;
    director_ = o.director_;
    ledWall_ = o.ledWall_;
    stagePositions_ = o.stagePositions_;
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
    project_ = std::move(project);
    effects_.clear();
    effectShadow_.clear();
    currentCueIndex_ = -1;
    transitionStart_ = time_; transitionFade_ = 0; transitionDelay_ = 0;
    cueFromValues_.clear(); cueFromPresent_.clear();
    stagePositions_.clear();
    director_.enabled = false;
    rebuild();
}

const core::Sequence* ShowEngine::activeSequence() const {
    auto it = project_.console.sequences.find(project_.console.activeSequenceId);
    return it == project_.console.sequences.end() ? nullptr : &it->second;
}
core::Sequence& ShowEngine::activeSequenceRef() {
    return project_.console.sequence(project_.console.activeSequenceId);
}

// ---------------------------------------------------------------- rebuild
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
    nextFrameSlot_ = 0;
    renderFrame();
    // Structure changed: patch/cue/programmer/effect models must refresh.
    bump(ChangeDomain::Patch);
    bump(ChangeDomain::CueList);
    bump(ChangeDomain::Programmer);
    bump(ChangeDomain::Effects);
    bump(ChangeDomain::Playback);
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
    if (changed) bump(ChangeDomain::Programmer);
    return true;
}
bool ShowEngine::releaseProgrammerAttribute(int fixtureId, const std::string& attribute) {
    const int s = slotIndex(fixtureId, attribute);
    if (s < 0) return false;
    const bool changed = programmerPresent_[static_cast<std::size_t>(s)] != 0;
    project_.console.programmer.releaseAttribute(fixtureId, attribute);
    programmerPresent_[static_cast<std::size_t>(s)] = 0;
    if (changed) bump(ChangeDomain::Programmer);
    return true;
}
void ShowEngine::clearProgrammer() {
    const bool changed = std::any_of(programmerPresent_.begin(),
        programmerPresent_.end(), [](char c) { return c != 0; });
    project_.console.programmer.clearValues();
    std::fill(programmerPresent_.begin(), programmerPresent_.end(), 0);
    if (changed) bump(ChangeDomain::Programmer);
}
std::optional<double> ShowEngine::programmerValue(int fixtureId,
                                                  const std::string& attribute) const {
    return project_.console.programmer.value(fixtureId, attribute);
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
        if (programmerPresent_[si]) value = programmerValues_[si];  // LTP override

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
    ++frame_;
    renderFrame();
    bump(ChangeDomain::Frame);
    const PlaybackState pb = playbackState();
    if (pb.transitionActive || pb.followRemainingSeconds >= 0)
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
    dmxMirror_.addLayer("director", 20);
    dmxMirror_.addLayer("effects", 30);
    dmxMirror_.addLayer("programmer", 40);
    dmxMirror_.setTime(time_);
    // Requested values only (see header): GM/blackout stay in ShowEngine.
    auto write = [&](const char* layer, std::size_t si, double v, bool htp) {
        const Slot& slot = slots_[si];
        const int universe = fixtureInfos_[static_cast<std::size_t>(slot.fixtureIndex)].universe;
        dmxMirror_.setAttributeNormalized(layer, universe, slot.channelOffset + 1,
                                          slot.bits, clamp01(v),
                                          htp ? core::MergeMode::Htp : core::MergeMode::Ltp);
    };
    for (std::size_t si = 0; si < slots_.size(); ++si) {
        const Slot& slot = slots_[si];
        write("default", si, slot.defaultValue, false);
        bool cuePresent = false;
        double cueValue = cueLayerValue(si, time_, cuePresent);
        if (cuePresent) {
            if (slot.isDimmer) cueValue *= cueLevel_;
            write("cue", si, cueValue, slot.isDimmer);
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
            write("director", si, v, slot.isDimmer);
        }
        if (slot.effectIndex >= 0) {
            const FlatEffect& fx = flatEffects_[static_cast<std::size_t>(slot.effectIndex)];
            if (fx.running)
                write("effects", si,
                      fx.phaser.evaluate(static_cast<std::size_t>(slot.effectPos),
                                         static_cast<std::size_t>(slot.effectCount), time_),
                      false);
        }
        if (programmerPresent_[si]) write("programmer", si, programmerValues_[si], false);
    }
    return dmxMirror_;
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
    for (char p : programmerPresent_) if (p) ++d.programmerValues;
    return d;
}
std::string ShowEngine::diagnosticsJson() const {
    const EngineDiagnostics d = diagnostics();
    std::string out = "{";
    out += "\"frame\":" + std::to_string(d.frame);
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
    out += ",\"frame\":" + std::to_string(versions_.frame) + "}";
    out += ",\"effects\":" + std::to_string(d.effectCount);
    out += ",\"programmerValues\":" + std::to_string(d.programmerValues);
    out += ",\"aiSubsystems\":[";
    const auto subs = aiHooks_.subsystems();
    for (std::size_t i = 0; i < subs.size(); ++i) {
        if (i) out += ",";
        out += "\"" + subs[i] + "\"";
    }
    out += "],\"demoMode\":true,\"physicalOutput\":false}";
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
    out += ",\"frame\":" + std::to_string(versions_.frame) + "}";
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
               std::string(sv.programmerPresent ? "true" : "false") + "}";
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
        if (in.action == "add") {
            if (in.param("id", 0) <= 0) errors.push_back("effect id must be > 0");
            if (effects_.effect(static_cast<int>(in.param("id", 0))))
                errors.push_back("effect id already in use");
            const std::string attr = in.textParam("attribute", "DIMMER");
            const int first = static_cast<int>(in.param("firstFixture", -1));
            const int last = static_cast<int>(in.param("lastFixture", first));
            bool any = false;
            for (int fid = first; fid <= last; ++fid)
                if (slotIndex(fid, attr) >= 0) any = true;
            if (!any) errors.push_back("no fixture in range has attribute '" + attr + "'");
            bool okWave = true;
            (void)waveformFromName(in.textParam("waveform", "SINE"), okWave);
            if (!okWave) errors.push_back("unknown waveform '" +
                                          in.textParam("waveform") + "'");
            range("speed", -10.0, 10.0); range("amplitude", 0.0, 1.0);
            range("offset", 0.0, 1.0); range("phaseSpread", -4.0, 4.0);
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
        if (in.action == "add") {
            core::EffectInstance fx;
            fx.id = static_cast<int>(in.param("id"));
            fx.name = in.textParam("name", "AI effect");
            fx.attribute = upper(in.textParam("attribute", "DIMMER"));
            const int first = static_cast<int>(in.param("firstFixture"));
            const int last = static_cast<int>(in.param("lastFixture", first));
            for (int fid = first; fid <= last; ++fid)
                if (slotIndex(fid, fx.attribute) >= 0) fx.fixtureIds.push_back(fid);
            bool ok = true;
            fx.phaser.waveform = waveformFromName(in.textParam("waveform", "SINE"), ok);
            fx.phaser.speedHz = in.param("speed", 1.0);
            fx.phaser.amplitude = in.param("amplitude", 0.5);
            fx.phaser.offset = in.param("offset", 0.5);
            fx.phaser.phaseSpread = in.param("phaseSpread", 1.0);
            addEffect(std::move(fx));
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
                   std::to_string(e.fixtureIds.size()) +
                   ",\"speedHz\":" + num(e.phaser.speedHz) + "}";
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
        {kSubsystemEffects, "Phaser effects (add/remove/set_running)"},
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
