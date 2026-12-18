#pragma once
// LUMEN ShowEngine: the end-to-end integration pipeline (engine slice).
//
//   Patch + fixture profiles (core::PatchManager)
//     -> Programmer values          (core::Programmer, LTP override layer)
//     -> Cue playback               (core::Sequence data: tracking / cue-only,
//                                    delay + fade, follow; own alloc-free
//                                    state machine over precomputed targets)
//     -> Effects / phasers          (core::EffectEngine data, evaluated per frame)
//     -> Neural Director intent     (audio::NeuralDirector rule baseline OR
//                                    ai::NeuralDirectorModel trained MLP;
//                                    both pass audio::SafetyGuards)
//     -> attribute resolution       (flat precomputed slot table: fixture
//                                    attribute -> universe/channel/bits)
//     -> layer merge                (same HTP/LTP semantics as core::DmxEngine
//                                    layers; see layer table below)
//     -> immutable frame snapshots  (rotating preallocated buffers, virtual
//                                    40 Hz clock, grand master + blackout)
//
// Layer merge (low -> high priority), identical to writing these layers into
// core::DmxEngine with the stated merge modes (syncToDmxEngine() does exactly
// that, on demand, for diagnostics/UI compatibility):
//   default    pri  0  LTP   profile default values (PAN/TILT centre, ...)
//   cue        pri 10  DIMMER=HTP, other attributes=LTP
//   director   pri 20  DIMMER=HTP (director cannot dim below the cue look),
//                      other attributes=LTP
//   effects    pri 30  LTP   phaser value replaces (modulates up AND down)
//   programmer pri 40  LTP   absolute override, including DIMMER downwards
// Merge is per attribute (not per byte), so 16/24/32-bit attributes never
// tear between coarse and fine bytes.
//
// Grand master scales intensity: DIMMER where the fixture has one, otherwise
// the colour attributes (virtual dimmer). Blackout forces every effective
// channel to 0 while `requested` values are preserved (as in DmxEngine).
// Note: DmxEngine's own grand master scales all channels; the mirror from
// syncToDmxEngine() therefore carries requested values (GM=1, no blackout).
//
// Real-time contract: after load/rebuild, tick()/runFrames() perform ZERO
// heap allocations (all buffers preallocated; verified by an allocation
// counter test that overrides global operator new). Mutating calls
// (patch/cue/effect/programmer/director-step/AI intents) may allocate; they
// are control-rate, not frame-rate. Virtual time is deterministic: the same
// sequence of calls always produces byte-identical frames.
//
// FrameView immutability: views point into one of 4 rotating frame buffers.
// A view stays valid and unchanged for the next 3 ticks; use copyFrame()
// for a retained owned copy. Demo mode only: virtual output, no physical
// DMX/network transmission exists in this code.
#include "lumen/ai/neural_director.h"
#include "lumen/audio/director.h"
#include "lumen/core/console.hpp"
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/effects.hpp"
#include "lumen/core/fixture.hpp"
#include "lumen/core/project.hpp"
#include "lumen/engine/ai_hooks.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lumen::engine {

inline constexpr double kFramePeriodSeconds = 1.0 / 40.0;  // virtual 40 Hz

struct UniverseFrame {
    int universe = 0;
    std::array<std::uint8_t, core::kChannelsPerUniverse> requested{};  // pre-master
    std::array<std::uint8_t, core::kChannelsPerUniverse> effective{};  // post GM/blackout
};

// Non-owning immutable view of one rendered frame (see header note).
struct FrameView {
    std::uint64_t frame = 0;
    double timeSeconds = 0.0;
    double grandMaster = 1.0;
    bool blackout = false;
    int cueNumber = 0;  // 0 = no cue active
    std::span<const UniverseFrame> universes;

    [[nodiscard]] std::uint8_t channel(int universe, int channel1to512) const;
    [[nodiscard]] std::uint8_t requestedChannel(int universe, int channel1to512) const;
    [[nodiscard]] int activeChannels() const;  // effective != 0
};

// Retained deep copy of a frame.
struct OwnedFrame {
    std::uint64_t frame = 0;
    double timeSeconds = 0.0;
    double grandMaster = 1.0;
    bool blackout = false;
    int cueNumber = 0;
    std::vector<UniverseFrame> universes;
    [[nodiscard]] std::uint8_t channel(int universe, int channel1to512) const;
    [[nodiscard]] std::uint8_t requestedChannel(int universe, int channel1to512) const;
};

struct FixtureInfo {
    int id = 0;
    std::string name, profileId, modeName;
    int universe = 1, address = 1, footprint = 0;
    bool hasDimmer = false, hasColor = false, hasPanTilt = false;
};

struct CueInfo {
    int number = 0;
    std::string name;
    double fadeIn = 0, fadeOut = 0, delay = 0;
    bool follow = false;
    double followTime = 0;
    bool current = false;
};

// Simulated audio state feeding the director (real capture lives in the
// audio slice; here it is the control surface the AI hook drives).
struct AudioState {
    double bpm = 128.0;
    double energy = 0.6;      // 0..1 (mapped to director rms)
    double bassRatio = 0.4;
    audio::Section section = audio::Section::Unknown;
    double sectionConfidence = 0.8;
    bool silence = false;
};

struct DirectorState {
    bool enabled = false;
    bool neuralUsed = false;  // true: trained MLP, false: rule baseline
    audio::LightingIntent intent;  // after SafetyGuards
    std::vector<std::string> safetyViolations;
    double amplitude = 1.0;   // movement amplitude scale (MLP head; 1 for rules)
    double speed = 1.0;       // movement speed scale (MLP head; 1 for rules)
};

struct StagePosition { double x = 0, y = 0, z = 0, rotationDeg = 0; };
struct LedWallState {
    int widthPx = 192, heightPx = 108;
    double brightness = 0.8;
    std::string content = "idle";
};

struct EngineDiagnostics {
    std::uint64_t frame = 0;
    double timeSeconds = 0;
    std::size_t fixtureCount = 0, universeCount = 0, attributeSlots = 0;
    int activeChannels = 0;
    int cueNumber = 0;
    double grandMaster = 1.0;
    bool blackout = false;
    bool directorEnabled = false, directorNeural = false;
    std::size_t effectCount = 0, programmerValues = 0;
};


// ---- UI-to-core binding layer (S02.10) ----
// Monotonic per-domain version counters: a Qt/QML model polls (or is
// notified) and refreshes only domains whose version moved. Counters bump
// only on an actual change, except Frame (every rendered tick) and Playback
// (every tick while a fade/follow countdown is running, so progress binds).
enum class ChangeDomain : std::uint32_t {
    None = 0, Patch = 1u << 0, Programmer = 1u << 1, CueList = 1u << 2,
    Playback = 1u << 3, Effects = 1u << 4, Master = 1u << 5,
    Director = 1u << 6, Frame = 1u << 7,
};
struct LiveVersions {
    std::uint64_t patch = 0, programmer = 0, cueList = 0, playback = 0;
    std::uint64_t effects = 0, master = 0, director = 0, frame = 0;
    [[nodiscard]] std::uint64_t any() const {
        return patch + programmer + cueList + playback + effects + master +
               director + frame;
    }
};
// Executor/playback snapshot for UI binding (single active sequence;
// executor fader = cueLevel). followRemainingSeconds < 0: no follow armed.
struct PlaybackState {
    int cueNumber = 0, cueIndex = -1, cueCount = 0, nextCueNumber = 0;
    double transitionProgress = 1.0;  // 0..1, 1 = settled
    bool transitionActive = false, inDelay = false;
    bool follow = false;
    double followTime = 0.0, followRemainingSeconds = -1.0;
    double cueLevel = 1.0, grandMaster = 1.0;
    bool blackout = false;
    double timeSeconds = 0.0;
    std::uint64_t frame = 0;
};
// One fixture attribute, live. Filled by index into caller storage:
// allocation-free, suitable for a QAbstractListModel data() call.
struct SlotValue {
    int fixtureId = 0;
    std::string_view attribute;
    int universe = 0, channel = 0, bits = 8;  // channel is 1-based start
    double defaultValue = 0.0;
    double liveValue = 0.0;       // requested (pre grand-master/blackout)
    double effectiveValue = 0.0;  // post grand-master/blackout
    bool programmerPresent = false;
    double programmerValue = 0.0;
};
// Change notification. Invoked synchronously after the change; the callback
// must NOT mutate the engine (queue to the UI thread / set a dirty flag).
using ChangeCallback =
    std::function<void(std::uint32_t domainMask, const LiveVersions&)>;

class ShowEngine {
public:
    ShowEngine();
    // Copies are deep; AI proposals/rollback closures are NOT carried over
    // (they capture the source engine), hooks are re-bound to the copy.
    ShowEngine(const ShowEngine& other);
    ShowEngine& operator=(const ShowEngine& other);
    ShowEngine(ShowEngine&& other);             // implemented as copy (see above)
    ShowEngine& operator=(ShowEngine&& other);

    static ShowEngine createDemoShow();
    // n moving spots + 2 cues + pan effect; benchmark / stress fixture.
    static ShowEngine createSyntheticShow(int fixtureCount);

    // ---- show loading / structure (control rate, may allocate) ----
    void loadProject(core::Project project);
    [[nodiscard]] const core::Project& project() const { return project_; }
    // Re-derive the flat slot/cue/effect/programmer tables from the source
    // models. Call after mutating project() through a non-const path you
    // obtained elsewhere; all ShowEngine mutators below call it for you.
    void rebuild();

    core::PatchResult patchFixture(core::FixtureInstance fixture);
    core::PatchResult unpatchFixture(int fixtureId);
    core::PatchResult moveFixture(int fixtureId, int universe, int address);
    [[nodiscard]] std::vector<FixtureInfo> fixtures() const;
    [[nodiscard]] std::size_t fixtureCount() const { return fixtureInfos_.size(); }
    [[nodiscard]] std::vector<int> universeIds() const { return universeIds_; }

    // ---- programmer (LTP override layer) ----
    // False if fixture/attribute unknown. Value clamped 0..1.
    bool setProgrammerAttribute(int fixtureId, const std::string& attribute, double v01);
    bool releaseProgrammerAttribute(int fixtureId, const std::string& attribute);
    void clearProgrammer();
    [[nodiscard]] std::optional<double> programmerValue(int fixtureId,
                                                        const std::string& attribute) const;

    // ---- cue playback (active sequence of the project) ----
    bool go();                 // advance; false if already at last cue / no cues
    bool back();               // previous cue; from first cue releases to none
    bool gotoCue(int number);
    void releaseCues();
    [[nodiscard]] int currentCueNumber() const;  // 0 = none
    [[nodiscard]] std::vector<CueInfo> cues() const;
    void addCue(core::Cue cue);
    // Store current programmer values as a cue (tracking sequence).
    bool storeCueFromProgrammer(int number, std::string name, double fadeIn);
    void setCueLevel(double v01);  // executor fader: scales cue DIMMER values
    [[nodiscard]] double cueLevel() const { return cueLevel_; }

    // ---- effects / phasers ----
    bool addEffect(core::EffectInstance effect);
    bool removeEffect(int effectId);
    bool setEffectRunning(int effectId, bool running);
    [[nodiscard]] std::size_t effectCount() const { return effects_.effectCount(); }

    // ---- master section ----
    void setGrandMaster(double v01);
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on);
    [[nodiscard]] bool blackout() const { return blackout_; }

    // ---- Neural Director (rule baseline + trained MLP) ----
    bool loadNeuralModel(const std::string& path, std::string* error = nullptr);
    [[nodiscard]] bool neuralModelLoaded() const { return mlp_.loaded(); }
    void setDirectorEnabled(bool enabled);
    [[nodiscard]] const DirectorState& directorState() const { return director_; }
    // One director decision from the current AudioState. useNeural=true
    // requires a loaded MLP and fails (no state change) without one.
    // On success the director layer is enabled.
    bool directorStep(bool useNeural, std::string* error = nullptr);
    bool directorSimulate(const AudioState& audio, bool useNeural,
                          std::string* error = nullptr);

    // ---- audio / stage / LED wall control state (AI-hook surfaces) ----
    [[nodiscard]] const AudioState& audioState() const { return audio_; }
    void setAudioState(AudioState state);
    bool setFixturePosition(int fixtureId, StagePosition pos);
    [[nodiscard]] std::optional<StagePosition> fixturePosition(int fixtureId) const;
    [[nodiscard]] const LedWallState& ledWallState() const { return ledWall_; }
    void setLedWallState(LedWallState state);

    // ---- frame rendering (allocation-free after rebuild) ----
    FrameView tick(double dtSeconds = kFramePeriodSeconds);
    FrameView runFrames(int frames);          // n virtual 40 Hz frames
    FrameView advance(double seconds);        // whole 40 Hz frames covering seconds
    [[nodiscard]] FrameView currentFrame() const { return currentView_; }
    [[nodiscard]] OwnedFrame copyFrame() const;
    [[nodiscard]] double now() const { return time_; }
    [[nodiscard]] std::uint64_t frameCount() const { return frame_; }
    [[nodiscard]] std::uint8_t dmxChannel(int universe, int channel1to512) const {
        return currentView_.channel(universe, channel1to512);
    }
    [[nodiscard]] std::uint8_t requestedChannel(int universe, int channel1to512) const {
        return currentView_.requestedChannel(universe, channel1to512);
    }

    // Write current layer values into a core::DmxEngine (requested values;
    // see header note) and return it. Control rate; allocates.
    const core::DmxEngine& syncToDmxEngine();

    // ---- diagnostics / JSON (control rate) ----
    [[nodiscard]] EngineDiagnostics diagnostics() const;
    [[nodiscard]] std::string diagnosticsJson() const;
    [[nodiscard]] std::string fixtureListJson() const;
    [[nodiscard]] std::string cueListJson() const;
    // One-shot JSON of every bindable live value (versions, playback incl.
    // followTime, master, programmer entries, per-slot live/effective
    // values, universe monitor summary). Control-rate (allocates); the
    // per-frame path is versions()/playbackState()/slotValue()/snapshots.
    [[nodiscard]] std::string liveStateJson() const;

    // ---- UI binding: versions, notification, alloc-free live reads ----
    [[nodiscard]] LiveVersions versions() const { return versions_; }
    void setChangeCallback(ChangeCallback cb) { changeCallback_ = std::move(cb); }
    [[nodiscard]] PlaybackState playbackState() const;
    [[nodiscard]] std::size_t slotCount() const { return slots_.size(); }
    // False if index out of range. No allocation.
    bool slotValue(std::size_t index, SlotValue& out) const;
    bool fixtureAttributeValue(int fixtureId, const std::string& attribute,
                               SlotValue& out) const;
    [[nodiscard]] std::size_t universeCount() const { return universeIds_.size(); }
    [[nodiscard]] int universeIdAt(std::size_t index) const {
        return index < universeIds_.size() ? universeIds_[index] : 0;
    }
    // DMX monitor: copy 512 requested and/or effective bytes (either pointer
    // may be null). Returns 512, or 0 for an unknown universe. No allocation.
    int universeSnapshot(int universe, std::uint8_t* requested512,
                         std::uint8_t* effective512) const;
    [[nodiscard]] int activeChannels() const { return currentView_.activeChannels(); }

    // ---- AI-native hooks ----
    [[nodiscard]] AiHookRegistry& aiHooks() { return aiHooks_; }
    [[nodiscard]] const AiHookRegistry& aiHooks() const { return aiHooks_; }
    // Direct validated-intent application used by hooks and previews.
    // Returns rollback closure; on validation failure returns empty and
    // fills `errors`. Prefer aiHooks().suggest/apply for agent workflows.
    std::function<void()> applyAiIntentDirect(const AiIntent& intent,
                                              std::vector<std::string>* errors);
    [[nodiscard]] std::vector<std::string> validateAiIntent(const AiIntent& intent) const;

private:
    enum class DirectorRole : std::uint8_t {
        None, Dimmer, Red, Green, Blue, White, Pan, Tilt, Strobe, Shutter
    };
    struct Slot {
        int fixtureIndex = -1;
        int attributeId = -1;    // into attributeNames_
        int universeIndex = -1;
        int channelOffset = 0;   // 0-based within universe
        int bits = 8;
        double defaultValue = 0;
        bool isDimmer = false;
        bool gmScaled = false;   // grand master applies (intensity/virtual dimmer)
        DirectorRole directorRole = DirectorRole::None;
        int effectIndex = -1;    // into flatEffects_ (last effect on slot wins)
        int effectPos = 0, effectCount = 0;
    };
    struct FlatEffect { core::Phaser phaser; bool running = true; };
    struct CueMeta {
        int number = 0; double fadeIn = 0, fadeOut = 0, delay = 0;
        bool follow = false; double followTime = 0;
    };
    struct DirectorFixtureScratch {
        double dimmer = 0, r = 0, g = 0, b = 0, w = 0, pan = 0.5, tilt = 0.5, strobe = 0;
    };

    void bump(ChangeDomain domain);
    void registerAiHooks();
    void rebuildEffectsFromShadow();
    void copyStateFrom(const ShowEngine& other);
    [[nodiscard]] const core::Sequence* activeSequence() const;
    core::Sequence& activeSequenceRef();
    [[nodiscard]] int slotIndex(int fixtureId, const std::string& attribute) const;
    [[nodiscard]] int fixtureIndex(int fixtureId) const;
    void captureCueFrom(double now);
    [[nodiscard]] double cueLayerValue(std::size_t slot, double now, bool& present) const;
    bool startCueTransition(int newIndex, double fade, double delay);
    void processFollow();
    void renderFrame();
    [[nodiscard]] std::string aiSnapshotJson(const std::string& subsystem) const;
    [[nodiscard]] AiPreview previewAiIntent(const AiIntent& intent) const;

    // Source-of-truth models (control rate).
    core::Project project_;
    core::EffectEngine effects_;
    std::vector<core::EffectInstance> effectShadow_;  // EffectEngine has no iteration API
    core::DmxEngine dmxMirror_;
    ai::NeuralDirectorModel mlp_;
    audio::NeuralDirector ruleDirector_;
    audio::SafetyGuards safety_;
    audio::ProfileStore profiles_;
    AiHookRegistry aiHooks_;

    // Control state.
    double time_ = 0.0;
    std::uint64_t frame_ = 0;
    double grandMaster_ = 1.0;
    bool blackout_ = false;
    double cueLevel_ = 1.0;
    int currentCueIndex_ = -1;
    double transitionStart_ = 0.0, transitionFade_ = 0.0, transitionDelay_ = 0.0;
    AudioState audio_;
    DirectorState director_;
    LedWallState ledWall_;
    std::map<int, StagePosition> stagePositions_;
    std::vector<double> mlpInput_;  // preallocated 203-float director input

    // Flat precomputed tables (rebuilt by rebuild(), read by renderFrame()).
    std::vector<FixtureInfo> fixtureInfos_;
    std::vector<int> universeIds_;
    std::vector<Slot> slots_;
    std::unordered_map<int, int> fixtureIndexById_;
    std::unordered_map<std::string, int> attributeIds_;
    std::unordered_map<std::int64_t, int> slotByFixtureAttr_;
    std::vector<std::string> attributeNames_;
    std::vector<double> liveValues_;       // requested, per slot, per frame
    std::vector<double> effectiveValues_;  // post GM/blackout, per slot
    LiveVersions versions_;
    ChangeCallback changeCallback_;  // not carried over by copies
    std::vector<double> programmerValues_;
    std::vector<char> programmerPresent_;
    std::vector<CueMeta> cueMetas_;
    std::vector<std::vector<double>> cueTargetValues_;   // [cue][slot], tracked
    std::vector<std::vector<char>> cueTargetPresent_;
    std::vector<double> cueFromValues_;
    std::vector<char> cueFromPresent_;
    std::vector<FlatEffect> flatEffects_;
    std::vector<DirectorFixtureScratch> directorScratch_;
    std::array<std::vector<UniverseFrame>, 4> frameSlots_;
    std::size_t nextFrameSlot_ = 0;
    FrameView currentView_{};
};

} // namespace lumen::engine
