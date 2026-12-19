#pragma once
// LUMEN ShowEngine: the end-to-end integration pipeline (engine slice).
//
//   Patch + fixture profiles (core::PatchManager)
//     -> Programmer values          (core::Programmer, LTP override layer)
//     -> Cue playback               (core::Sequence data: tracking / cue-only,
//                                    delay + fade, follow; own alloc-free
//                                    state machine over precomputed targets)
//     -> Executor layer             (ExecutorOutput / playback2 arbitration,
//                                    multiple assigned sequences)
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
//   executor   pri 15  internal executor arbitration; DIMMER=HTP against
//                      lower layers, other attributes=LTP
//   director   pri 20  DIMMER=HTP (director cannot dim below lower layers),
//                      other attributes=LTP
//   effects    pri 30  LTP   phaser value replaces (modulates up AND down)
//   fx-snapshot pri 35 LTP   frozen fx2 editor snapshot (explicit adopt/
//                      update only): above cue/executor/director/core
//                      effects so the adopted look is what plays, below
//                      programmer so the operator can always tweak over
//                      it, below highlight/park/GM/blackout (safety tools)
//   sneak      pri 38  LTP   timed release transition (see SneakState):
//                            above fx-snapshot so the return path is what
//                            plays, below programmer so a fresh operator
//                            tweak wins instantly; captured programmer
//                            values are released at start, so the layer
//                            is visible without writing samples into the
//                            programmer. Highlight/park/GM/blackout above.
//   programmer pri 40  LTP   absolute override, including DIMMER downwards
//   align/fan  (no layer)    align/fan/phase programmer session (see
//                            AlignFanState): ordered selection + grid
//                            coordinates captured by identity, preview
//                            computed by the progtools core, apply is
//                            one atomic programmer (pri 40) write of
//                            the changed rows only; phase-x/y is a
//                            preview for the fx editor, never applied.
//   home       (no layer)    home/default session (see HomeState):
//                            editable per-attribute default registry +
//                            ordered selection/scope captured by
//                            identity, preview live -> home over real
//                            slots only, apply is one atomic
//                            programmer (pri 40) write of changed rows.
//   clone      (no layer)    clone session (see CloneState): source +
//                            ordered targets/scope/mode (copy|mirror
//                            PAN/TILT), preview from the live
//                            programmer, apply atomic pri 40 changed
//                            rows only. Neither is an output layer.
//   progdata   (no layer)    progdata profile (see ProgdataState):
//                            groups/selections/templates/stored
//                            programmer values (int 0..255) owned by
//                            the engine and persisted in SHOWEXEC;
//                            template apply edits the STORED values
//                            only (CP366 semantics), and a separate
//                            stored->live session previews/applies
//                            them into the programmer (pri 40).
//   macrodata  (declared layer, inert) macrodata profile (see
//                            MacrodataState): macro/trigger registry
//                            owned by the engine and persisted in
//                            SHOWEXEC; a profile->live session
//                            previews/applies identity rows into the
//                            declared macro-library layer. That layer
//                            is data only at the programmer priority
//                            slot (pri 40 ordering declared): it is
//                            never rendered, never mapped to values
//                            or commands, and no macro/trigger is
//                            ever executed in this slice.
//   teachdata  (declared layer, inert) teachdata profile (see
//                            TeachdataState): Teach example/template
//                            registry owned by the engine and
//                            persisted in SHOWEXEC; a profile->live
//                            session previews/applies identity rows
//                            into the declared teach-library layer.
//                            That layer is data only at the
//                            programmer priority slot (pri 40
//                            ordering declared): palette/energy are
//                            example data with no fixture/attribute
//                            mapping in the core, so it is never
//                            rendered, never mapped to programmer
//                            values, and no Director inference or
//                            teach intent is ever executed here.
//   userdata   (declared layer, inert) userdata profile (see
//                            UserdataState): user profile/template/
//                            saved-session-record registry owned by
//                            the engine and persisted in SHOWEXEC; a
//                            profile->live session previews/applies
//                            identity rows into the declared
//                            user-library layer. That layer is data
//                            only at the programmer priority slot
//                            (pri 40 ordering declared, stable
//                            kind:id order): it is never rendered,
//                            never sets a current operator/locale/
//                            theme, performs no login/auth, stores
//                            no credential, and saved session
//                            records trigger nothing.
//   tcdata     (declared layer, inert) tcdata profile (see
//                            TcdataState): timecode cue/template
//                            registry + encode profile owned by
//                            the engine and persisted in
//                            SHOWEXEC; a profile->live session
//                            previews/applies identity rows
//                            (profile:default singleton, cue:id,
//                            template:id) into the declared
//                            timecode-library layer. That layer
//                            is catalog data only at the
//                            programmer priority slot (pri 40 /
//                            catalogOrder 40 ordering declared,
//                            stable kind:id order): it is never
//                            rendered, no timecode device/
//                            source/clock is read, the enabled
//                            flag arms/fires nothing, and
//                            cue/playback/programmer/output are
//                            untouched (TX OFF).
//   beatdata   (declared layer, inert) beatdata profile (see
//                            BeatdataState): track-profile/beat-
//                            grid/preset catalog owned by the
//                            engine and persisted in SHOWEXEC; a
//                            profile->live session previews/
//                            applies identity rows (profile:id,
//                            preset:id) into the declared
//                            beat-library layer. That layer is
//                            catalog data only at the programmer
//                            priority slot (pri 40 / catalogOrder
//                            40 ordering declared, stable kind:id
//                            order): it is never rendered, no
//                            audio device/file is read or
//                            analysed, no playback/current-track
//                            exists, and programmer/cue/output
//                            are untouched (TX OFF).
//   cmddata    (declared layer, inert) cmddata profile (see
//                            CmddataState): command/macro/preset/
//                            template text library owned by the
//                            engine and persisted in SHOWEXEC; a
//                            profile->live session previews/
//                            applies identity rows (profile:default
//                            singleton, command:name, macro:name,
//                            preset:name, template:name) into the
//                            declared command-library layer. That
//                            layer is catalog data only at the
//                            programmer priority slot (pri 40 /
//                            catalogOrder 40 ordering declared,
//                            stable kind:name order): it is never
//                            rendered, no line is ever executed,
//                            expanded/rendered text is preview
//                            only, credential-like text is refused,
//                            and programmer/cue/playback/output
//                            are untouched (TX OFF).
//   paldata    (no layer)    paldata profile (see PaldataState):
//                            gradient palette registry/templates/
//                            teach/saved searches owned by the
//                            engine and persisted in SHOWEXEC; a
//                            palette->live session samples the
//                            gradient across an ordered fixture
//                            selection and applies RED/GREEN/BLUE
//                            into the programmer (pri 40).
//   attrdata   (no layer)    attrdata profile (see AttrdataState):
//                            attribute/color/preset/template
//                            registries owned by the engine and
//                            persisted in SHOWEXEC; preset/template/
//                            color apply edits the STORED registry
//                            only (CP369 semantics), and a separate
//                            stored->live session previews/applies
//                            the declared writable mapping into the
//                            programmer (pri 40) for an ordered
//                            fixture selection.
//   blind      (no layer)    blind programmer session (see BlindState):
//                            edits a captured copy of the programmer
//                            and NEVER touches live output; apply is an
//                            atomic three-way merge written back into
//                            the programmer (pri 40) for session
//                            identities only, so highlight 45 / park
//                            50 / GM / blackout keep winning above it.
//                            A separate blind layer was rejected: it
//                            would freeze a look fighting programmer
//                            tweaks instead of editing the programmer.
//   highlight  pri 45  DIMMER only, dynamic: focused fixtures = level,
//                            every other patched DIMMER = below-layer value
//                            x othersFactor (Highlight) or 0 (Solo)
//   park       pri 50  LTP   parked fixture/attribute held immune to every
//                            layer below (incl. DIMMER downwards vs HTP);
//                            only grand master + blackout sit above park
// Merge is per attribute (not per byte), so 16/24/32-bit attributes never
// tear between coarse and fine bytes.
//
// Grand master scales intensity: DIMMER where the fixture has one, otherwise
// the colour attributes (virtual dimmer). Blackout forces every effective
// channel to 0 while `requested` values are preserved (as in DmxEngine).
// Grand master and blackout are owned by ShowEngine only. Executor playback
// forces its own grand master to 1 and blackout off, avoiding double scaling.
// Note: DmxEngine's own grand master scales all channels; the mirror from
// syncToDmxEngine() therefore carries requested values (GM=1, no blackout).
//
// Real-time contract: with no executors assigned, after load/rebuild,
// tick()/runFrames() perform ZERO heap allocations (all buffers preallocated;
// verified by an allocation counter test that overrides global operator new).
// With executors assigned, playback2 evaluation allocates small maps per frame.
// Mutating calls (patch/cue/executor/effect/programmer/director-step/AI intents)
// may allocate; they are control-rate, not frame-rate. Virtual time is
// deterministic: the same sequence of calls always produces byte-identical
// frames.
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
#include "lumen/engine/executor_output.hpp"
#include "lumen/attrdata/attrdata.hpp"
#include "lumen/beatdata/beatdata.hpp"
#include "lumen/cmddata/cmddata.hpp"
#include "lumen/macrodata/macrodata.hpp"
#include "lumen/paldata/paldata.hpp"
#include "lumen/progdata/progdata.hpp"
#include "lumen/tcdata/tcdata.hpp"
#include "lumen/teachdata/teachdata.hpp"
#include "lumen/userdata/userdata.hpp"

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
    std::size_t parkCount = 0, parkActiveCount = 0;
    std::size_t fxSnapshotCount = 0, fxSnapshotActiveCount = 0;
    std::size_t fxSnapshotInactive = 0;
    bool alignFanCaptured = false;
    std::size_t alignFanCount = 0, alignFanActiveCount = 0;
    std::size_t alignFanInactive = 0, alignFanChangedCount = 0;
    std::size_t alignFanStaleCount = 0;
    bool alignFanHasPreview = false, alignFanHasPhase = false;
    bool alignFanCanApply = false;
    bool blindCaptured = false;
    std::size_t blindCount = 0, blindActiveCount = 0, blindInactive = 0;
    std::size_t blindDiffCount = 0, blindConflictCount = 0;
    bool blindCanApply = false;
    bool sneakRunning = false;
    std::size_t sneakCount = 0, sneakActiveCount = 0, sneakInactive = 0;
    std::size_t sneakChangedCount = 0;
    double sneakElapsed = 0, sneakTotal = 0, sneakProgress = 0;
    bool highlightActive = false;
    std::size_t highlightSelection = 0, highlightFocusActive = 0;
    std::size_t highlightDimmedActive = 0, highlightInactive = 0;
    std::size_t executorCount = 0, activeExecutorCount = 0;
    // Appended (home/clone sessions, no output layer).
    bool homeCaptured = false;
    std::size_t homeCount = 0, homeActiveCount = 0, homeInactive = 0;
    std::size_t homeChangedCount = 0, homeStaleCount = 0;
    std::size_t homeDefaultsCount = 0;
    bool homeHasPreview = false, homeCanApply = false;
    bool cloneCaptured = false;
    std::size_t cloneCount = 0, cloneActiveCount = 0, cloneInactive = 0;
    std::size_t cloneChangedCount = 0, cloneStaleCount = 0;
    bool cloneHasPreview = false, cloneCanApply = false;
    // Appended (progdata profile + stored->live session, no layer).
    bool progdataCaptured = false;
    std::size_t progdataCount = 0, progdataActiveCount = 0;
    std::size_t progdataInactive = 0, progdataChangedCount = 0;
    std::size_t progdataStaleCount = 0, progdataMissingSlotCount = 0;
    std::size_t progdataGroupCount = 0, progdataSelectionCount = 0;
    std::size_t progdataTemplateCount = 0, progdataStoredCount = 0;
    bool progdataHasPreview = false, progdataCanApply = false;
    // Appended (attrdata profile + stored->live session, no layer).
    bool attrdataCaptured = false;
    std::size_t attrdataCount = 0, attrdataActiveCount = 0;
    std::size_t attrdataInactive = 0, attrdataChangedCount = 0;
    std::size_t attrdataStaleCount = 0, attrdataMissingSlotCount = 0;
    std::size_t attrdataUnsupportedCount = 0;
    std::size_t attrdataAttributeCount = 0, attrdataColorCount = 0;
    std::size_t attrdataPresetCount = 0, attrdataTemplateCount = 0;
    bool attrdataHasPreview = false, attrdataCanApply = false;
    // Appended (paldata profile + palette->live session, no layer).
    bool paldataCaptured = false;
    std::size_t paldataCount = 0, paldataActiveCount = 0;
    std::size_t paldataInactive = 0, paldataChangedCount = 0;
    std::size_t paldataStaleCount = 0, paldataMissingSlotCount = 0;
    std::size_t paldataPaletteCount = 0, paldataTemplateCount = 0;
    std::size_t paldataLockedCount = 0, paldataFavoriteCount = 0;
    bool paldataHasPreview = false, paldataCanApply = false;
    // Appended (macrodata profile + inert macro-library layer).
    bool macrodataCaptured = false;
    std::size_t macrodataCount = 0, macrodataChangedCount = 0;
    std::size_t macrodataStaleCount = 0, macrodataLockedCount = 0;
    std::size_t macrodataMacroCount = 0, macrodataLiveCount = 0;
    std::size_t macrodataTemplateCount = 0, macrodataPresetCount = 0;
    std::size_t macrodataTriggerCount = 0;
    bool macrodataHasPreview = false, macrodataCanApply = false;
    // Appended (teachdata profile + inert teach-library layer).
    bool teachdataCaptured = false;
    std::size_t teachdataCount = 0, teachdataChangedCount = 0;
    std::size_t teachdataStaleCount = 0, teachdataLockedCount = 0;
    std::size_t teachdataExampleCount = 0, teachdataLiveCount = 0;
    std::size_t teachdataTemplateCount = 0, teachdataBuiltinCount = 0;
    std::size_t teachdataSessionCount = 0;
    bool teachdataHasPreview = false, teachdataCanApply = false;
    // Appended (userdata profile + inert user-library layer).
    bool userdataCaptured = false;
    std::size_t userdataCount = 0, userdataChangedCount = 0;
    std::size_t userdataStaleCount = 0, userdataLockedCount = 0;
    std::size_t userdataProfileCount = 0, userdataLiveCount = 0;
    std::size_t userdataTemplateCount = 0;
    std::size_t userdataSessionCount = 0;
    bool userdataHasPreview = false, userdataCanApply = false;
    // Appended (tcdata profile + inert timecode-library layer).
    bool tcdataCaptured = false;
    std::size_t tcdataCount = 0, tcdataChangedCount = 0;
    std::size_t tcdataStaleCount = 0, tcdataLockedCount = 0;
    std::size_t tcdataCueCount = 0, tcdataLiveCount = 0;
    std::size_t tcdataTemplateCount = 0;
    std::size_t tcdataEnabledCount = 0;
    bool tcdataHasPreview = false, tcdataCanApply = false;
    // Appended (beatdata profile + inert beat-library layer).
    bool beatdataCaptured = false;
    std::size_t beatdataCount = 0, beatdataChangedCount = 0;
    std::size_t beatdataStaleCount = 0, beatdataLockedCount = 0;
    std::size_t beatdataProfileCount = 0, beatdataLiveCount = 0;
    std::size_t beatdataPresetCount = 0;
    std::size_t beatdataGridCount = 0;
    bool beatdataHasPreview = false, beatdataCanApply = false;
    // Appended (cmddata profile + inert command-library layer).
    bool cmddataCaptured = false;
    std::size_t cmddataCount = 0, cmddataChangedCount = 0;
    std::size_t cmddataStaleCount = 0, cmddataLockedCount = 0;
    std::size_t cmddataCommandCount = 0, cmddataLiveCount = 0;
    std::size_t cmddataMacroCount = 0, cmddataPresetCount = 0;
    std::size_t cmddataTemplateCount = 0;
    bool cmddataHasPreview = false, cmddataCanApply = false;
};


// ---- UI-to-core binding layer (S02.10) ----
// Monotonic per-domain version counters: a Qt/QML model polls (or is
// notified) and refreshes only domains whose version moved. Counters bump
// only on an actual change, except Frame (every rendered tick) and Playback
// (every tick while a fade/follow countdown is running, so progress binds).
enum class ChangeDomain : std::uint32_t {
    None = 0, Patch = 1u << 0, Programmer = 1u << 1, CueList = 1u << 2,
    Playback = 1u << 3, Effects = 1u << 4, Master = 1u << 5,
    Director = 1u << 6, Frame = 1u << 7, Park = 1u << 8,
    Highlight = 1u << 9, FxSnapshot = 1u << 10, Sneak = 1u << 11,
    Blind = 1u << 12, AlignFan = 1u << 13, Home = 1u << 14,
    Clone = 1u << 15, Progdata = 1u << 16, Attrdata = 1u << 17,
    Paldata = 1u << 18, Macrodata = 1u << 19, Teachdata = 1u << 20,
    Userdata = 1u << 21, Tcdata = 1u << 22, Beatdata = 1u << 23,
    Cmddata = 1u << 24,
};
struct LiveVersions {
    std::uint64_t patch = 0, programmer = 0, cueList = 0, playback = 0;
    std::uint64_t effects = 0, master = 0, director = 0, frame = 0, park = 0;
    std::uint64_t highlight = 0;
    std::uint64_t fxSnapshot = 0;
    std::uint64_t sneak = 0;
    std::uint64_t blind = 0;
    std::uint64_t alignFan = 0;
    std::uint64_t home = 0;   // appended
    std::uint64_t clone = 0;  // appended
    std::uint64_t progdata = 0;  // appended
    std::uint64_t attrdata = 0;  // appended
    std::uint64_t paldata = 0;   // appended
    std::uint64_t macrodata = 0; // appended
    std::uint64_t teachdata = 0; // appended
    std::uint64_t userdata = 0; // appended
    std::uint64_t tcdata = 0;   // appended
    std::uint64_t beatdata = 0; // appended
    std::uint64_t cmddata = 0;  // appended
    [[nodiscard]] std::uint64_t any() const {
        return patch + programmer + cueList + playback + effects + master +
               director + frame + park + highlight + fxSnapshot + sneak +
               blind + alignFan + home + clone + progdata + attrdata + paldata +
               macrodata + teachdata + userdata + tcdata + beatdata + cmddata;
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
    bool parkedPresent = false;   // park layer (pri 50) holds this slot
    double parkedValue = 0.0;
    bool highlightPresent = false;  // highlight layer (pri 45, DIMMER only)
    double highlightValue = 0.0;    // resolved at last render, pre-park/GM
    int highlightRole = 0;  // 0 none | 1 focus | 2 dimmed | 3 solo-off
    bool fxSnapshotPresent = false;  // fx-snapshot layer (pri 35)
    double fxSnapshotValue = 0.0;
    bool sneakPresent = false;  // sneak layer (pri 38) holds this slot
    double sneakValue = 0.0;    // sampled at last render, pre-programmer
    double sneakFrom = 0.0;     // captured programmer (merged pri 40) value
    double sneakBase = 0.0;     // captured underlying merge (pri <= 35)
    bool blindPresent = false;       // identity is in the blind session
    bool blindValuePresent = false;  // blind buffer holds a value
    double blindValue = 0.0;         // blind buffer (never live output)
    bool blindBasePresent = false;   // programmer held it at capture
    double blindBaseValue = 0.0;     // captured programmer value
    bool blindConflict = false;      // unresolved three-way conflict
    bool blindMergedPresent = false; // merge preview (live if conflict)
    double blindMergedValue = 0.0;
    bool alignFanPresent = false;    // identity is in the align/fan session
    int alignFanIndex = -1;          // ordered selection index
    bool alignFanBasePresent = false;  // programmer held it at capture/op
    double alignFanBaseValue = 0.0;
    bool alignFanPreviewPresent = false;
    double alignFanPreviewValue = 0.0;  // progtools preview, not output
    bool alignFanChanged = false;    // preview != preview-time live
    bool alignFanClamped = false;
    bool alignFanStale = false;      // live moved since preview
    bool alignFanPhasePresent = false;
    double alignFanPhaseDeg = 0.0;   // 0..<360, fx-editor preview only
    // Appended: home session row on this slot (preview, not output).
    bool homePresent = false;
    int homeIndex = -1;              // ordered selection index
    bool homeBasePresent = false;    // programmer held it at preview
    double homeBaseValue = 0.0;
    bool homePreviewPresent = false; // a home default is registered
    double homePreviewValue = 0.0;
    bool homeChanged = false;
    bool homeStale = false;          // live moved since preview
    int homeRole = 0;  // 0 none|1 home|2 already|3 missing-live|4 no-home
    // Appended: clone session row on this slot (preview, not output).
    bool clonePresent = false;
    int cloneIndex = -1;             // ordered target index
    bool cloneBasePresent = false;   // target programmer at preview
    double cloneBaseValue = 0.0;
    bool cloneSourceBasePresent = false;  // source programmer at preview
    double cloneSourceBaseValue = 0.0;
    bool clonePreviewPresent = false;
    double clonePreviewValue = 0.0;  // copy/mirror value apply writes
    bool cloneChanged = false;
    bool cloneStale = false;  // target or source live moved since preview
    int cloneRole = 0;  // 0 none|1 clone|2 already|3 missing-target|
                        // 4 no-source|5 self
    // Appended: progdata stored->live session row (preview only).
    bool progdataPresent = false;
    int progdataIndex = -1;          // stored fixture ordinal
    int progdataStoredValue = 0;     // int 0..255 in the profile
    bool progdataBasePresent = false;  // programmer held it at preview
    double progdataBaseValue = 0.0;
    bool progdataPreviewPresent = false;
    double progdataPreviewValue = 0.0;  // stored / 255, never output
    bool progdataChanged = false;
    bool progdataStale = false;  // live or slot presence moved
    int progdataRole = 0;  // 0 none|1 apply|2 already|3 missing-live|
                           // 4 missing-slot
    // Appended: attrdata stored->live session row (preview only).
    bool attrdataPresent = false;
    int attrdataIndex = -1;          // ordered selection index
    bool attrdataBasePresent = false;  // programmer held it at preview
    double attrdataBaseValue = 0.0;
    bool attrdataPreviewPresent = false;  // writable mapping exists
    double attrdataPreviewValue = 0.0;  // normalized, never output
    bool attrdataChanged = false;
    bool attrdataStale = false;  // live or slot presence moved
    int attrdataRole = 0;  // 0 none|1 apply|2 already|3 missing-live|
                           // 4 missing-slot|5 unsupported
    // Appended: paldata palette->live session row (preview only).
    bool paldataPresent = false;
    int paldataIndex = -1;          // ordered selection index
    double paldataPosition = 0.0;   // sampled gradient t 0..1
    bool paldataBasePresent = false;  // programmer held it at preview
    double paldataBaseValue = 0.0;
    bool paldataPreviewPresent = false;
    double paldataPreviewValue = 0.0;  // sampled channel/255, no output
    bool paldataChanged = false;
    bool paldataStale = false;  // live or slot presence moved
    int paldataRole = 0;  // 0 none|1 apply|2 already|3 missing-live|
                          // 4 missing-slot
};
// One parked fixture/attribute (identity-based, survives rebuild/move).
// active=false: fixture currently unpatched; entry retained, re-patching
// the same fixture id reactivates it. Never transmitted (TX OFF).
struct ParkEntry {
    int fixtureId = 0;
    std::string attribute;
    double value = 0.0;        // 0..1
    std::string source;        // manual | current | import
    bool active = false;
};
// Highlight/Solo focusing overlay state (identity-based selection).
// mode: off|highlight|solo; step -1 = whole selection focused, else the
// selection index focused (Next/Last stepping lives in the highlight
// core/bridge; the engine adopts the resolved state). focusActive /
// dimmedActive count patched DIMMER fixtures currently focused /
// dimmed-or-solo-off (0 when off); inactive counts selection entries
// not currently patched with a DIMMER (retained, re-patch reactivates).
// Temporary tool: NOT persisted in the show file, cleared on
// loadProject; copies carry it. Never transmitted (TX OFF).
struct HighlightState {
    std::string mode = "off";
    std::vector<int> selection;
    int step = -1;
    double level = 1.0, othersFactor = 0.15;
    std::size_t focusActive = 0, dimmedActive = 0, inactive = 0;
};
// One adopted fx2-editor snapshot value (identity-based, survives
// rebuild/move). active=false: fixture currently unpatched (or profile
// lost the attribute); entry retained, re-patching reactivates it.
// Only attributes the fx2 render actually wrote (track attributes) are
// ever adopted by the bridge, so non-track attributes are never zeroed
// by this layer. Never transmitted (TX OFF).
struct FxSnapshotEntry {
    int fixtureId = 0;
    std::string attribute;
    double value = 0.0;  // 0..1, decoded from the rendered DMX bytes
    bool active = false;
};
// Adopted fx snapshot state. Frozen at adoption: draft edits, undo/redo
// and phase advance do NOT move this layer; an explicit re-adopt
// (update) recaptures it. Persisted in the SHOWEXEC codec (identity
// lines after park; old codecs without them load with no snapshot).
struct FxSnapshotState {
    std::vector<FxSnapshotEntry> entries;
    std::string source;  // fx2 | manual | import (empty = no snapshot)
    double phase = 0.0;  // editor phase captured at adoption
    std::size_t activeCount = 0, inactive = 0;
};
// One captured sneak/release entry (identity-based, survives
// rebuild/move; active=false while unpatched, re-patch reactivates).
// `from` is the programmer value at capture; `base` is the underlying
// merged output at capture (default/cue/executor/director/effects/
// fx-snapshot, i.e. pri <= 35 -- NOT a programmer snapshot, and
// excluding highlight/park/grand-master/blackout tools above).
// delay = selection-order index * stagger (sneak core semantics).
struct SneakEntry {
    int fixtureId = 0;
    std::string attribute;
    double from = 0.0, base = 0.0, delay = 0.0;
    bool changed = false;  // from != base
    bool active = false;
};
// Sneak/release transition state. Phase: idle|running|completed|
// cancelled. Start captures from/base per identity, releases the
// captured programmer values and fades on the pri-38 layer over the
// deterministic virtual clock (tick/advance); completion removes the
// layer, revealing the live underlying output (which may have moved
// during the fade -- that reveal is the release). Cancel freezes the
// current sample into the programmer (no jump; attributes the
// operator re-tweaked during the fade keep their programmer value).
// Start/cancel/complete are undoable/redoable (sneakUndo/sneakRedo).
// NOT persisted: no SHOWEXEC/show-file lines, cleared on load/import,
// and saveShowFile refuses while running so a mid-transition state is
// never saved as a final state. Never transmitted (TX OFF).
struct SneakState {
    std::string phase = "idle";
    std::vector<int> targets;  // ordered selection
    std::string scope = "all", curve = "smooth";
    double duration = 0.0, stagger = 0.0, total = 0.0;
    double elapsed = 0.0, progress = 0.0;  // progress = elapsed/total
    std::vector<SneakEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    bool canUndo = false, canRedo = false;
};
// One blind-session identity (fixture + attribute, survives
// rebuild/move; active=false while unpatched, re-patch reactivates).
// Presence is significant: absent != 0. base* is the raw programmer
// state at capture (the blind buffer starts there); baseMerge is the
// merged requested output at capture (pri <= 40, excluding
// highlight/park/grand-master/blackout) kept as context only -- it is
// never written back, so lower layers are not baked into the
// programmer. blind* is the edited buffer. live* / kind / conflict /
// resolution / merged* are computed against the CURRENT programmer
// every time the state is read or applied (preview never goes stale
// into an apply): diff = blind != live; a per-attribute conflict is
// only when BOTH sides moved from base differently (blind-only
// auto-resolves blind, live-only auto-resolves live, so a live tweak
// during blind editing is never silently overwritten).
struct BlindEntry {
    int fixtureId = 0;
    std::string attribute;
    bool basePresent = false;
    double baseValue = 0.0;
    double baseMerge = 0.0;
    bool blindPresent = false;
    double blindValue = 0.0;
    bool active = false;
    // Computed vs current programmer (filled by blindState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool liveMoved = false, blindMoved = false;
    bool diff = false;
    std::string kind;        // "" | added | removed | changed (blind vs live)
    bool conflict = false;   // unresolved under current strategy
    std::string resolution;  // "" | live | blind (explicit or automatic)
    bool mergedPresent = false;
    double mergedValue = 0.0;  // live side while conflict is unresolved
};
// Blind programmer session state. strategy: per-attribute (default) |
// keep-live | keep-blind. Apply (blindApply) recomputes the merge at
// apply time, refuses atomically while conflicts are unresolved, and
// writes only session identities whose merged state differs from the
// live programmer (identities outside the session are untouched --
// no clear+rewrite of the whole programmer as in the CP362 UI-core
// session); afterwards the session rebases onto the merged state.
// Capture/edit/remove/reset/strategy/resolve/apply/discard are
// undoable/redoable snapshots; undoing an apply is guarded: it
// refuses if the programmer moved again after the apply, instead of
// clobbering the newer live edit. NOT persisted: no SHOWEXEC/show
// lines, cleared on load/import, and saveShowFile refuses while the
// session has unapplied diffs (a blind session in progress is never
// saved as a final state; a clean captured session may save).
// Never transmitted (TX OFF).
struct BlindState {
    bool captured = false;
    std::string strategy = "per-attribute";
    std::vector<BlindEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t liveCount = 0, blindCount = 0;
    std::size_t diffCount = 0, conflictCount = 0;
    bool canApply = false, canUndo = false, canRedo = false;
};
// One align/fan capture row (input): ordered fixture identity plus
// optional selgrid coordinates (each 0..1 when hasGrid).
struct AlignFanCaptureRow {
    int fixtureId = 0;
    bool hasGrid = false;
    double gridX = 0.0, gridY = 0.0;
};
// One align/fan session row (identity-based, survives rebuild/move;
// active=false while unpatched, re-patch reactivates). base* is the
// programmer presence/value at capture, refreshed to the live
// programmer at every op (the preview is computed from live, never
// from a stale capture) and rebased to the applied state by apply.
// live* is the current programmer, computed on every read. changed =
// preview differs from base (the fixed write set, epsilon 1e-9,
// presence significant); stale = live moved from base since the
// preview (any row, changed or not) and blocks apply atomically.
struct AlignFanEntry {
    int fixtureId = 0;
    int index = 0;
    bool hasGrid = false;
    double gridX = 0.0, gridY = 0.0;
    bool basePresent = false;
    double baseValue = 0.0;
    bool previewPresent = false;
    double previewValue = 0.0;
    bool clamped = false;
    bool phasePresent = false;
    double phaseDeg = 0.0;
    bool active = false;
    // Computed vs current programmer (filled by alignFanState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Align/fan/phase programmer session state. Ops (progtools core
// semantics/ranges): align-first/last/mean/min/max, fan (centre
// 0..1, spread 0..2), gradient (from/to 0..1), mirror, invert,
// shuffle (deterministic seed, stored), step (delta -1..1),
// fan-x/fan-y (grid), phase-x/phase-y (offset 0..1 cycles, spread
// -4..4 cycles, wrapped degrees, preview only -- phase is not an
// attribute and apply refuses it; the panel sends it to the fx
// editor explicit distribution). Ops reading current values refuse
// when any row has no programmer value (never invented);
// fan/gradient/fan-x/fan-y set missing rows. Apply writes only the
// fixed changed set into the programmer (pri 40, below highlight
// 45 / park 50 / GM / blackout), transactionally after full
// validation; unpatched rows write their identity so re-patch
// reactivates them. Capture/op/clear/apply/discard are
// undoable/redoable snapshots (cap 32); apply undo/redo is guarded
// and refuses (history unchanged) if the programmer moved since.
// NOT persisted: no SHOWEXEC/show lines, cleared with history on
// load/import, saveShowFile refuses an unapplied changed or phase
// preview. Never transmitted (TX OFF).
struct AlignFanState {
    bool captured = false;
    std::string attribute;
    std::string op;
    double opA = 0.0, opB = 0.0;
    std::uint32_t opSeed = 0;
    std::vector<AlignFanEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t missingCount = 0, gridCount = 0;
    std::size_t changedCount = 0, clampedCount = 0, staleCount = 0;
    bool hasPreview = false, hasPhase = false;
    bool canApply = false, canUndo = false, canRedo = false;
};
// One home-session row (identity fixture+attribute, survives
// rebuild/move; active=false while unpatched, re-patch reactivates).
// Rows exist only for real slots of selected fixtures in scope at
// preview time -- an attribute the fixture lacks is never invented,
// and a slot gained later joins only on preview recompute. base* is
// the programmer presence/value at preview (presence significant);
// preview* is the registered home default (absent = no-home row).
// changed = preview differs from base (missing-live creates the
// value); stale = live moved from base since preview (every row,
// changed or not) and blocks apply atomically.
struct HomeEntry {
    int fixtureId = 0;
    int index = 0;  // ordered selection index
    std::string attribute;
    bool basePresent = false;
    double baseValue = 0.0;
    bool previewPresent = false;
    double previewValue = 0.0;
    std::string role;  // home|already|missing-live|no-home
    bool active = false;
    // Computed vs current programmer (filled by homeState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Home/default session state. The default registry is per-attribute
// desk defaults (home core semantics, editable/remove/reset,
// persisted in SHOWEXEC -- see executorStateSerialize); the session
// (selection/scope/preview) is work in progress, NOT persisted,
// cleared on load/import, saveShowFile refuses an unapplied changed
// preview. Registry edits invalidate an open preview (recompute to
// re-preview) so stale defaults never apply. Apply writes only the
// fixed changed set into the programmer (pri 40, below highlight 45
// / park 50 / GM / blackout), transactionally after the stale guard;
// unpatched rows write their identity, re-patch reactivates.
// Capture/preview/clear/apply/discard and registry edits are
// undoable/redoable snapshots (cap 32); apply undo/redo is guarded.
// Never transmitted (TX OFF).
struct HomeState {
    bool captured = false;
    std::vector<int> selection;  // ordered
    std::string scope = "all";
    std::map<std::string, double> defaults;
    std::vector<HomeEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t missingCount = 0, noHomeCount = 0, staleCount = 0;
    bool hasPreview = false;
    bool canApply = false, canUndo = false, canRedo = false;
};
// One clone-session row (identity target fixture+attribute; same
// identity/active rules as HomeEntry). base* = target programmer at
// preview, sourceBase* = source programmer at preview (both
// presence-significant, both stale-guarded: a source tweak --
// including a no-source attribute gaining a value -- blocks apply).
// preview* = copy value, or mirror-reflected PAN/TILT (1-v,
// normalized programmer values; clone core semantics).
struct CloneEntry {
    int fixtureId = 0;
    int index = 0;  // ordered target index
    std::string attribute;
    bool basePresent = false;
    double baseValue = 0.0;
    bool sourceBasePresent = false;
    double sourceBaseValue = 0.0;
    bool previewPresent = false;
    double previewValue = 0.0;
    // clone|already|missing-target|no-source|self
    std::string role;
    bool active = false;
    // Computed vs current programmer (filled by cloneState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool sourceLivePresent = false;
    double sourceLiveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Clone session state: source + ordered targets (duplicates
// refused; source may be a target = self rows, never written),
// scope + mode copy|mirror. Preview recompute may change
// scope/mode and refreshes target+source bases from live. Apply /
// undo / persistence rules mirror HomeState except nothing is
// persisted (no codec lines). Never transmitted (TX OFF).
struct CloneState {
    bool captured = false;
    int source = 0;
    std::vector<int> targets;  // ordered
    std::string scope = "all", mode = "copy";
    std::vector<CloneEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t missingCount = 0, noSourceCount = 0, selfCount = 0;
    std::size_t staleCount = 0;
    bool hasPreview = false;
    bool canApply = false, canUndo = false, canRedo = false;
};
// One progdata stored->live session row (identity fixture+attribute).
// storedValue is the profile int (0..255); previewValue = stored/255.
// Rows exist for every stored identity, including fixtures without
// the slot (role missing-slot, active=false, never written -- apply
// does not invent identity values for missing slots). base* is the
// live programmer presence/value at preview (presence significant:
// absent != explicit 0); baseActive is slot presence at preview.
// changed counts writable rows only; stale = live presence/value or
// slot presence moved since preview (every row, incl. already and
// missing-slot) and blocks apply atomically.
struct ProgdataEntry {
    int fixtureId = 0;
    int index = 0;  // stored fixture ordinal (sorted fixture order)
    std::string attribute;  // normalized uppercase token
    int storedValue = 0;    // 0..255
    bool basePresent = false;
    double baseValue = 0.0;
    bool baseActive = false;
    double previewValue = 0.0;
    // apply|already|missing-live|missing-slot
    std::string role;
    bool active = false;
    // Computed vs current programmer/slots (filled by progdataState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Progdata profile + stored->live session state. The profile
// (name, group/selection registry, value templates, stored
// programmer values) is engine-owned and persisted in SHOWEXEC
// (marker + hex LUMEN-PROGDATA codec; old codec without the marker
// loads the empty default profile). Template apply edits the
// STORED values only, preserving CP366 semantics; the session is
// the separate explicit stored->live transfer: capture snapshots
// stored identities, preview recomputes from current stored data,
// apply writes only changed writable rows into the programmer
// (pri 40, below highlight 45 / park 50 / GM / blackout) and never
// rewrites the stored profile. Session NOT persisted, cleared on
// load/import; saveShowFile refuses an unapplied changed (writable)
// preview -- already/missing-slot rows never block saving. Two
// undo domains, cap 32 each: profile undo/redo (registry + stored
// snapshots) and session undo/redo (capture/preview/clear/apply/
// discard, apply guarded by the programmer state). Any real
// profile edit/import/undo invalidates an open preview (identical
// no-op edits do not). Engine validation is stricter than the
// progdata core and declared: values strict int 0..255 (never
// clamped), attributes normalized uppercase tokens (normalization
// collisions with different values refused atomically), fixture
// ids 1..100000 deduped/sorted, caps 256 groups/selections/
// templates, 512 fixtures per set, 64 attrs per template, 8192
// stored values / session rows. Never transmitted (TX OFF).
struct ProgdataState {
    bool captured = false;
    bool hasPreview = false;
    progdata::Profile profile;
    std::vector<ProgdataEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t missingLiveCount = 0, missingSlotCount = 0;
    std::size_t staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
};
// Engine-owned attrdata profile: the CP369 registries (attributes
// scalar/color/beam/depth, named colors, preset/template catalogs)
// plus the profile name. Persisted in SHOWEXEC as marker + hex
// full snapshot (LUMEN-ATTRDATA-UI/1 framing); the core
// LUMEN-ATTRDATA codec import/export covers name + attribute
// registry only and is labelled as such.
struct AttrdataProfile {
    std::string name{"Default"};
    attrdata::Registry registry;
    attrdata::ColorRegistry colors;
    attrdata::Catalog presets;
    attrdata::Catalog templates;
};
// One attrdata stored->live session row (identity fixture +
// programmer attribute, expanded from one stored attribute
// component). Declared writable mapping, never clamped:
//   scalar: id uppercased token; unit "%" value 0..100 -> /100,
//           unit "" or "01" value 0..1 as-is; other units or
//           out-of-range values are unsupported rows.
//   color:  expands RED/GREEN/BLUE/WHITE, channel /255.
//   beam:   unit "%" only; PAN/TILT -100..100 -> (v+100)/200,
//           ZOOM/FOCUS/IRIS/SHUTTER 0..100 -> /100.
//   depth:  always unsupported (mm range, no programmer mapping).
// Unsupported and missing-slot rows are never written. base* is
// the live programmer presence/value at preview (presence
// significant); baseActive is slot presence at preview. changed
// counts writable active rows only; stale = live presence/value
// or slot presence moved since preview (every row, incl. already,
// missing-slot and unsupported; returning to the exact preview
// state clears it) and blocks apply atomically. Duplicate
// programmer identities from different stored attributes refuse
// capture/preview atomically (flat slot row would be ambiguous).
struct AttrdataEntry {
    int fixtureId = 0;
    int index = 0;  // ordered selection index
    std::string sourceId;    // stored attribute id
    std::string kind;        // scalar|color|beam|depth
    std::string component;   // "" | red|green|blue|white | pan|...
    std::string attribute;   // programmer attribute token
    std::string storedText;  // stored value, human readable
    bool writable = false;
    bool basePresent = false;
    double baseValue = 0.0;
    bool baseActive = false;
    bool previewPresent = false;
    double previewValue = 0.0;
    // apply|already|missing-live|missing-slot|unsupported
    std::string role;
    bool active = false;
    // Computed vs current programmer/slots (filled by attrdataState()).
    bool livePresent = false;
    double liveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Attrdata profile + stored->live session state. Preset/template/
// color apply edits the STORED registry only, preserving CP369
// semantics; the session is the separate explicit stored->live
// transfer for an ordered fixture selection (patched at capture,
// duplicates refused): capture snapshots the expansion, preview
// recomputes from current stored data + selection, apply writes
// only changed writable rows into the programmer (pri 40, below
// highlight 45 / park 50 / GM / blackout) and never rewrites the
// stored profile. Session NOT persisted, cleared on load/import;
// saveShowFile refuses an unapplied changed (writable) preview --
// already/missing-slot/unsupported rows never block saving. Two
// undo domains, cap 32 each: profile undo/redo (registry
// snapshots) and session undo/redo (capture/preview/clear/apply/
// discard, apply guarded by the programmer state). Any real
// profile edit/import/undo invalidates an open preview (identical
// no-op edits do not). Engine validation is stricter than the
// attrdata core and declared: ids [A-Za-z0-9_.-] <=64, names/labels
// <=128 valid UTF-8 no controls, units <=32 token or "%", caps
// 256 attributes/colors/presets/templates, 64 attrs per preset,
// 512 selection fixtures, 8192 session rows. Never transmitted
// (TX OFF).
struct AttrdataState {
    bool captured = false;
    bool hasPreview = false;
    AttrdataProfile profile;
    std::vector<int> selection;  // ordered, as captured
    std::vector<AttrdataEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t missingLiveCount = 0, missingSlotCount = 0;
    std::size_t unsupportedCount = 0;
    std::size_t staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
};

// Engine-owned paldata profile: the CP402 gradient palette
// registry (locked/favorite/note/order), user templates, AI teach
// feedback and saved searches, plus the profile name. Persisted in
// SHOWEXEC as marker + hex full snapshot (LUMEN-PALDATA-UI/1
// framing, template names preserved); the core LUMEN-PALDATA
// import/export covers the palette registry only and is labelled
// as such. Search view, batch/import results, report/preview text
// and the AI proposal are transient (not persisted).
struct PaldataProfile {
    std::string name{"Default"};
    paldata::Registry registry;
    paldata::TemplateRegistry templates;
    paldata::TeachFeedback teach;
    std::map<std::string, paldata::Filter> savedSearches;
};
// One paldata palette->live session row (identity fixture +
// RED/GREEN/BLUE programmer attribute). Declared sampling, never
// clamped: fixture i of n samples t = offset + spread*frac with
// frac = n==1 ? 0 : i/(n-1) (reverse flips frac); offset/spread
// are 0..1 with offset+spread <= 1, refused otherwise. Step holds
// the previous stop, Linear interpolates; colorSpace Linear
// interpolates in linear light (sRGB EOTF), SRgb in encoded
// values; cyclic wraps t==1 to 0. Alpha interpolates linearly and
// premultiplies RGB (declared: no WHITE/DIMMER is written).
// Missing-slot rows are never written. base* is the live
// programmer presence/value at preview; baseActive is slot
// presence at preview. changed counts active rows only; stale =
// live presence/value or slot presence moved since preview (every
// row; returning to the exact preview state clears it) and blocks
// apply atomically.
struct PaldataEntry {
    int fixtureId = 0;
    int index = 0;  // ordered selection index
    std::string paletteId;
    std::string component;   // red|green|blue
    std::string attribute;   // RED|GREEN|BLUE
    double position = 0.0;   // sampled gradient t
    std::uint32_t rgba = 0;  // sampled premultiplied 0xRRGGBBAA
    std::string storedText;  // "#RRGGBBAA @ t"
    bool basePresent = false;
    double baseValue = 0.0;
    bool baseActive = false;
    bool previewPresent = false;
    double previewValue = 0.0;
    // apply|already|missing-live|missing-slot
    std::string role;
    bool active = false;
    bool livePresent = false;
    double liveValue = 0.0;
    bool changed = false;
    bool stale = false;
};
// Paldata profile + palette->live session state. Registry edits
// keep CP402 core semantics (locked palettes refuse edit/remove/
// move/rename/batch/import-replace); the session is the separate
// explicit palette->live transfer for an ordered fixture
// selection (patched at capture, duplicates refused): capture
// snapshots the sampled rows, preview recomputes from the current
// stored palette + selection/offset/spread/reverse, apply writes
// only changed rows into the programmer (pri 40, below highlight
// 45 / park 50 / GM / blackout) and never rewrites the stored
// profile. Session NOT persisted, cleared on load/import;
// saveShowFile refuses an unapplied changed preview. Two undo
// domains, cap 32 each: profile undo/redo (profile snapshots) and
// session undo/redo (capture/preview/clear/apply/discard, apply
// guarded by the programmer state). Any real profile edit/import/
// undo invalidates an open preview (identical no-op edits do
// not). Engine caps declared: 256 palettes, 128 templates, 64
// saved searches, 256 teach signatures, 512 selection fixtures.
// Never transmitted (TX OFF).
struct PaldataState {
    bool captured = false;
    bool hasPreview = false;
    PaldataProfile profile;
    std::vector<int> selection;  // ordered, as captured
    std::string paletteId;
    double offset = 0.0, spread = 1.0;
    bool reverse = false;
    std::vector<PaldataEntry> entries;
    std::size_t activeCount = 0, inactive = 0;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t missingLiveCount = 0, missingSlotCount = 0;
    std::size_t staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    paldata::BatchResult batch;
    paldata::ImportResult importResult;
    paldata::PaletteProposal proposal;
    std::string previewText;
    std::string reportText;
};

// Engine-owned macrodata profile: the CP404 macro/trigger registry
// (locked/favorite/note/order), user templates, presets, AI teach
// feedback and saved searches. Persisted in SHOWEXEC as marker +
// hex full snapshot (LUMEN-MACRODATA-UI/1 framing) together with
// the applied macro-library layer; the core LUMEN-MACRO-PROFILE
// import/export covers the macro registry only and is labelled as
// such. Search view, batch/import results, report/preview text and
// the AI proposal are transient (not persisted). Macros/triggers
// are opaque data: enabled is a stored flag only, no listener,
// scheduler, dispatcher or execution path exists (TX OFF).
struct MacrodataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    macrodata::Registry registry;
    macrodata::TeachFeedback teach;
    std::map<std::string, macrodata::Query> savedSearches;
};
// One profile->live macro-library session row (identity macro.id;
// trigger identity is (macro.id, trigger.id) inside the copied
// record). role: add|update|remove|already|locked-live. A live
// locked macro that would change/remove is locked-live and blocks
// apply atomically. stale = profile or live record for this id
// moved since preview (exact return clears it); ids appearing or
// disappearing outside the captured union also count stale.
struct MacrodataEntry {
    std::string macroId;
    std::string name;
    std::optional<macrodata::Macro> profileMacro;
    std::optional<macrodata::Macro> liveMacro;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Macrodata profile + profile->live session state. Registry edits
// keep CP404 core semantics (locked macros refuse edit/remove/
// move/rename/batch/import-replace); the session is the separate
// explicit transfer into the declared inert macro-library layer
// (pri 40 ordering declared, never rendered, programmer untouched,
// no value/command mapping). Capture snapshots the identity diff,
// preview recomputes it, apply atomically replaces the live layer
// with the profile macros (changed rows only conceptually; order
// follows the profile registry) and never executes anything.
// Session NOT persisted, cleared on load/import; saveShowFile
// refuses an unapplied changed preview. Profile and live layer
// persist. Two undo domains, cap 32 each: profile undo/redo and
// session undo/redo (apply guarded by live-layer state, no-clobber).
// Any real profile edit/import/undo invalidates an open preview
// (identical no-op edits do not). Engine caps declared: 256
// macros, 128 templates, 64 presets, 64 saved searches, 256 teach
// signatures, 64 triggers/macro, 32 tags/macro. TX OFF.
struct MacrodataState {
    bool captured = false;
    bool hasPreview = false;
    MacrodataProfile profile;
    std::vector<macrodata::Macro> live;
    std::vector<MacrodataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    macrodata::BatchResult batch;
    macrodata::ImportResult importResult;
    macrodata::MacroProposal proposal;
    std::string previewText;
    std::string reportText;
};
// Engine-owned teachdata profile: the CP393 Teach example registry
// (synthetic factory templates + user examples, locked/favorite/
// order), AI Teach feedback counters and saved searches. Persisted
// in SHOWEXEC as marker + hex full snapshot (LUMEN-TEACHDATA-UI/1
// framing) together with the applied teach-library layer; the core
// LUMEN-TEACHDATA/1 import/export covers the example registry only
// and is labelled as such (imported data carries no Teach counters
// and cannot forge builtin provenance: a builtin example must stay
// an exact synthetic factory template, or its core rename-policy
// "-N" variant, in profile and live alike). Search view, batch/
// import results, report text and the AI intent preview are
// transient (not persisted). Examples are opaque data: palette and
// energy/intensity/movement have no fixture/attribute mapping in
// the core, no Director inference runs, external dataset sources
// do not exist, and physical output stays blocked (TX OFF).
struct TeachdataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    teachdata::Registry registry;
    teachdata::TeachStats teach;
    std::map<std::string, teachdata::Filter> savedSearches;
};
// One profile->live teach-library session row (identity
// example.id). role: add|update|remove|already|locked-live. A live
// locked example that would change/remove is locked-live and
// blocks apply atomically. stale = profile or live record for
// this id moved since preview (exact return clears it); ids
// appearing or disappearing outside the captured union also count
// stale.
struct TeachdataEntry {
    std::string exampleId;
    std::string name;
    std::optional<teachdata::Example> profileExample;
    std::optional<teachdata::Example> liveExample;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Teachdata profile + profile->live session state. Registry edits
// keep CP393 core semantics (locked examples refuse edit/remove/
// move/batch/import-replace; unlocking always allowed); the
// session is the separate explicit transfer into the declared
// inert teach-library layer (pri 40 ordering declared, never
// rendered, programmer untouched, no value mapping: a palette
// colour becomes a programmer value only after a fixture/
// attribute/target mapping exists, which the core does not have).
// Capture snapshots the identity diff, preview recomputes it,
// apply atomically replaces the live layer with the profile
// examples (changed rows only conceptually; order follows the
// profile registry) and never executes an intent or inference.
// Session NOT persisted, cleared on load/import; saveShowFile
// refuses an unapplied changed preview. Profile and live layer
// persist. Two undo domains, cap 32 each: profile undo/redo
// (Teach counters included) and session undo/redo (apply guarded
// by live-layer state, no-clobber). Any real profile edit/import/
// undo invalidates an open preview (identical no-op edits do
// not). Engine caps declared: 256 examples, 128 templates, 64
// saved searches. TX OFF.
struct TeachdataState {
    bool captured = false;
    bool hasPreview = false;
    TeachdataProfile profile;
    std::vector<teachdata::Example> live;
    std::vector<TeachdataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    teachdata::BatchResult batch;
    std::string batchOp;
    teachdata::ImportResult importResult;
    teachdata::Intent preview;
    bool previewSet = false;
    std::string reportText;
    int reportFormat = 0;
};

// Engine-owned userdata profile: the S27.91 Store (user profiles,
// profile templates, saved session records; locked/favorite/note/
// registry order), AI Teach feedback (counters + rejected
// signatures) and saved searches. Persisted in SHOWEXEC as marker
// + hex full snapshot (LUMEN-USERDATA-UI/1 framing) together with
// the applied user-library layer; the core LUMEN-USERDATA-2/1
// import/export covers the Store only and is labelled as such
// (imported data carries no Teach/saved searches). Search view,
// batch/import results, report text, codec preview and AI proposal
// are transient (not persisted). No login/auth is performed, no
// credential is stored (core refuses credential-like preference
// keys; the snapshot is an envelope, not encryption), no current
// operator/locale/theme is set, saved session records are inert
// data, and physical output stays blocked (TX OFF).
struct UserdataSavedSearch {
    userdata::ProfileFilter filter;
    int sortIdx = 3;  // core ProfileSort order
    bool descending = false;
    bool operator==(const UserdataSavedSearch& o) const {
        return filter.text == o.filter.text &&
               filter.locale == o.filter.locale &&
               filter.tag == o.filter.tag &&
               filter.favorites_only == o.filter.favorites_only &&
               filter.locked_only == o.filter.locked_only &&
               filter.has_sessions_only ==
                   o.filter.has_sessions_only &&
               sortIdx == o.sortIdx && descending == o.descending;
    }
};
struct UserdataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    userdata::Store store;
    userdata::TeachFeedback teach;
    std::map<std::string, UserdataSavedSearch> savedSearches;
};
// One profile->live user-library session row (identity kind:id,
// kind profile|template|session; stable profile,template,session
// order). role: add|update|remove|already|locked-live. A live
// locked profile that would change/remove is locked-live (an
// integrity guard, not an access control) and blocks apply
// atomically. stale = profile or live record for this identity
// moved since preview (exact return clears it); identities
// appearing/disappearing outside the captured union also stale.
// Records are canonical field text for exact comparison.
struct UserdataEntry {
    std::string kind;
    std::string recordId;
    std::string name;
    std::optional<std::string> profileRecord;
    std::optional<std::string> liveRecord;
    bool liveLocked = false;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Userdata profile + profile->live session state. Registry edits
// keep S27.91 core semantics (locked profiles refuse edit/remove/
// move/rename/batch/import-replace; explicit unlock reaches them;
// profile referenced by saved session records cannot be removed);
// the session is the separate explicit transfer into the declared
// inert user-library layer (pri 40 ordering declared, never
// rendered, programmer/current operator/locale/theme untouched,
// no login/auth, no credential). Capture snapshots the identity
// diff, preview recomputes it, apply atomically replaces the live
// layer with the profile Store. Session NOT persisted, cleared on
// load/import; saveShowFile refuses an unapplied changed preview.
// Profile and live layer persist. Two undo domains, cap 32 each:
// profile undo/redo (Teach/saved searches included) and session
// undo/redo (apply guarded by live-layer state, no-clobber). Any
// real profile edit/import/undo invalidates an open preview
// (identical no-op edits do not). Engine caps declared: 256 user
// profiles, 128 templates, 256 saved session records, 64 saved
// searches, snapshot 1 MiB decoded. TX OFF.
struct UserdataState {
    bool captured = false;
    bool hasPreview = false;
    UserdataProfile profile;
    userdata::Store live;
    std::vector<UserdataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    userdata::BatchResult batch;
    std::string batchOp;
    userdata::ImportResult importResult;
    userdata::ProfileProposal proposal;
    std::string previewText;
    std::string reportText;
    int reportFormat = 0;
};

// Engine-owned tcdata profile: the S23.91 CueRegistry (encode
// profile singleton + timecode cues + user templates;
// locked/favorite/note/tags/registry order), AI Teach feedback
// (counters + rejected signatures) and saved searches. Persisted
// in SHOWEXEC as marker + hex full snapshot (LUMEN-TCDATA-UI/1
// framing) together with the applied timecode-library layer; the
// core LUMEN-TCDATA/2/1 import/export covers the CueRegistry
// only and is labelled as such (imported data carries no Teach/
// saved searches). Search view, batch/import results, report
// text and AI proposal/preview are transient (not persisted).
// Cues are static catalog labels: no timecode device/source/
// clock is read, no current position/tick/transport exists, the
// enabled flag arms and fires nothing, cue/playback/programmer
// are untouched, and physical output stays blocked (TX OFF).
struct TcdataSavedSearch {
    tcdata::CueFilter filter;
    int sortIdx = 2;  // core SortField order (timecode)
    bool descending = false;
    bool operator==(const TcdataSavedSearch& o) const {
        return filter.text == o.filter.text &&
               filter.enabled == o.filter.enabled &&
               filter.from == o.filter.from &&
               filter.through == o.filter.through &&
               filter.tags_any == o.filter.tags_any &&
               filter.favorites_only == o.filter.favorites_only &&
               filter.locked_only == o.filter.locked_only &&
               sortIdx == o.sortIdx && descending == o.descending;
    }
};
struct TcdataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    tcdata::CueRegistry registry{tcdata::EncodeProfile{}};
    tcdata::TeachFeedback teach;
    std::map<std::string, TcdataSavedSearch> savedSearches;
};
// One profile->live timecode-library session row (identity
// kind:id, kind profile|cue|template; the encode profile is the
// profile:default singleton metadata row, stable
// profile,cue,template order). role:
// add|update|remove|already|locked-live. A locked destination
// catalog cue/template that would change/remove is locked-live
// (an editorial integrity guard, not an active/armed cue) and
// blocks apply atomically. stale = profile or live record for
// this identity moved since preview (exact return clears it);
// identities appearing/disappearing outside the captured union
// also stale. Records are canonical field text for exact
// comparison (raw timecode fields, so an encode-profile change
// previews as the singleton row only).
struct TcdataEntry {
    std::string kind;
    std::string recordId;
    std::string name;
    std::optional<std::string> profileRecord;
    std::optional<std::string> liveRecord;
    bool liveLocked = false;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Tcdata profile + profile->live session state. Registry edits
// keep S23.91 core semantics (locked cues/templates refuse
// edit/remove/move/rename/batch/import-replace; explicit unlock
// reaches locked cues; encode-profile change revalidates every
// cue/template); the session is the separate explicit transfer
// into the declared inert timecode-library layer (pri 40 /
// catalogOrder 40 ordering declared, never rendered, no clock/
// source/device, enabled flag fires nothing, programmer/cue/
// playback/output untouched). Capture snapshots the identity
// diff, preview recomputes it, apply atomically replaces the
// live catalog with the profile CueRegistry. Session NOT
// persisted, cleared on load/import; saveShowFile refuses an
// unapplied changed preview. Profile and live layer persist.
// Two undo domains, cap 32 each: profile undo/redo (Teach/saved
// searches included) and session undo/redo (apply guarded by
// live-layer state, no-clobber). Any real profile edit/import/
// undo invalidates an open preview (identical no-op edits do
// not). Engine caps declared: 256 cues, 128 templates, 64 saved
// searches, snapshot 1 MiB decoded. TX OFF.
struct TcdataState {
    bool captured = false;
    bool hasPreview = false;
    TcdataProfile profile;
    tcdata::CueRegistry live{tcdata::EncodeProfile{}};
    std::vector<TcdataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    tcdata::BatchResult batch;
    std::string batchOp;
    tcdata::ImportResult importResult;
    tcdata::CueProposal proposal;
    std::string previewText;
    std::string reportText;
    int reportFormat = 0;
};
// Engine-owned beatdata profile: the S22.91 Catalog (track
// profiles with beat grids + grid presets; locked/favorite/
// note/tags/registry order), AI Teach feedback (counters +
// rejected signatures) and saved searches. Persisted in
// SHOWEXEC as marker + hex full snapshot (LUMEN-BEATDATA-UI/1
// framing) together with the applied beat-library layer; the
// core LUMEN_BEATDATA/2 catalog codec import/export covers the
// Catalog only and is labelled as such (imported data carries
// no Teach/saved searches). Search view, batch/import results,
// report text and AI proposal/preview are transient (not
// persisted). Profiles/grids are static catalog data: no audio
// device/file is read or analysed, no playback/current-track/
// beat phase exists, cue/playback/programmer are untouched,
// and physical output stays blocked (TX OFF).
struct BeatdataSavedSearch {
    beatdata::Filter filter;
    int sortIdx = 1;  // core SortBy order (title)
    bool descending = false;
    bool operator==(const BeatdataSavedSearch& o) const {
        return filter.text == o.filter.text &&
               filter.tag == o.filter.tag &&
               filter.min_duration_ms == o.filter.min_duration_ms &&
               filter.max_duration_ms == o.filter.max_duration_ms &&
               filter.min_bpm == o.filter.min_bpm &&
               filter.max_bpm == o.filter.max_bpm &&
               filter.tags_any == o.filter.tags_any &&
               filter.favorites_only == o.filter.favorites_only &&
               filter.locked_only == o.filter.locked_only &&
               sortIdx == o.sortIdx && descending == o.descending;
    }
};
struct BeatdataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    beatdata::Catalog catalog;
    beatdata::TeachFeedback teach;
    std::map<std::string, BeatdataSavedSearch> savedSearches;
};
// One profile->live beat-library session row (identity kind:id,
// kind profile|preset, stable profile,preset order). role:
// add|update|remove|already|locked-live. A locked destination
// catalog profile/preset that would change/remove is
// locked-live (an editorial integrity guard, not a playing
// track) and blocks apply atomically. stale = profile or live
// record for this identity moved since preview (exact return
// clears it); identities appearing/disappearing outside the
// captured union also stale. Records are canonical field text
// for exact comparison (registry/preset order is part of a
// record, so a pure reorder previews as update).
struct BeatdataEntry {
    std::string kind;
    std::string recordId;
    std::string name;
    std::optional<std::string> profileRecord;
    std::optional<std::string> liveRecord;
    bool liveLocked = false;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Beatdata profile + profile->live session state. Catalog
// edits keep S22.91 core semantics (locked profiles/presets
// refuse edit/remove/move/rename/batch/import-replace;
// explicit unlock reaches locked profiles); the session is
// the separate explicit transfer into the declared inert
// beat-library layer (pri 40 / catalogOrder 40 ordering
// declared, never rendered, no audio device/file/playback,
// programmer/cue/playback/output untouched). Capture
// snapshots the identity diff, preview recomputes it, apply
// atomically replaces the live catalog with the profile
// Catalog. Session NOT persisted, cleared on load/import;
// saveShowFile refuses an unapplied changed preview. Profile
// and live layer persist. Two undo domains, cap 32 each:
// profile undo/redo (Teach/saved searches included) and
// session undo/redo (apply guarded by live-layer state,
// no-clobber). Any real profile edit/import/undo invalidates
// an open preview (identical no-op edits do not). Engine caps
// declared: 256 track profiles, 128 presets, 1024 grids,
// 64 saved searches, snapshot 1 MiB decoded. TX OFF.
struct BeatdataState {
    bool captured = false;
    bool hasPreview = false;
    BeatdataProfile profile;
    beatdata::Catalog live;
    std::vector<BeatdataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    beatdata::BatchResult batch;
    std::string batchOp;
    beatdata::ImportResult importResult;
    beatdata::ProfileProposal proposal;
    std::string previewText;
    std::string reportText;
    int reportFormat = 0;
};

// Engine-owned cmddata profile: the S10.91 text library
// (commands/macros/presets/templates; locked/favorite/note/
// tags/registry order), AI Teach feedback (counters + rejected
// signatures) and saved searches. Persisted in SHOWEXEC as
// marker + hex full snapshot (LUMEN-CMDDATA-UI/1 framing)
// together with the applied command-library layer; the core
// LUMEN-CMD-PROFILE/2 catalog codec import/export covers the
// library only and is labelled as such. Search view, batch/
// import results, report/expansion/render text and AI
// proposal/preview are transient (not persisted). Lines are
// static text: nothing is executed, expanded/rendered text is
// preview only, credential-like text is refused at commit,
// cue/playback/programmer are untouched, TX OFF.
struct CmddataSavedSearch {
    std::string text;
    int kindIdx = -1;  // -1 any, 0 command, 1 macro, 2 preset, 3 template
    int sortIdx = 3;   // core SortOrder (registry)
    std::vector<std::string> tags;
    bool favoritesOnly = false;
    bool lockedOnly = false;
    bool operator==(const CmddataSavedSearch&) const = default;
};
struct CmddataProfile {
    std::string id{"default"};
    std::string name{"Default"};
    cmddata::Profile library = [] {
        cmddata::Profile p;
        p.name = "Default";
        return p;
    }();
    cmddata::TeachFeedback teach;
    std::map<std::string, CmddataSavedSearch> savedSearches;
};
// One profile->live command-library session row (identity
// kind:name, kind profile|command|macro|preset|template;
// profile:default is the library name+registry-order
// singleton). role: add|update|remove|already|locked-live.
// A locked destination entry that would change/remove is
// locked-live (editorial integrity guard, not a running
// command) and blocks apply atomically. stale = profile or
// live record for this identity moved since preview (exact
// return clears it); identities appearing/disappearing
// outside the captured union also stale.
struct CmddataEntry {
    std::string kind;
    std::string recordId;
    std::string name;
    std::optional<std::string> profileRecord;
    std::optional<std::string> liveRecord;
    bool liveLocked = false;
    std::string role;
    bool changed = false;
    bool stale = false;
};
// Cmddata profile + profile->live session state. Library
// edits keep S10.91 core semantics (locked entries refuse
// edit/remove/move/rename/batch/import-replace; explicit
// unlock reaches locked; referenced command/macro removal
// refused); the session is the separate explicit transfer
// into the declared inert command-library layer (pri 40 /
// catalogOrder 40 ordering declared, never rendered, never
// executed, programmer/cue/playback/output untouched).
// Capture snapshots the identity diff, preview recomputes
// it, apply atomically replaces the live library with the
// profile library. Session NOT persisted, cleared on
// load/import; saveShowFile refuses an unapplied changed
// preview. Profile and live layer persist. Two undo domains,
// cap 32 each: profile undo/redo (Teach/saved searches
// included) and session undo/redo (apply guarded by
// live-layer state, no-clobber). Any real profile edit/
// import/undo invalidates an open preview (identical no-op
// edits do not). Engine caps declared: 256 entries per kind,
// 4096 script lines, 64 saved searches, snapshot 1 MiB
// decoded. TX OFF.
struct CmddataState {
    bool captured = false;
    bool hasPreview = false;
    CmddataProfile profile;
    cmddata::Profile live = [] {
        cmddata::Profile p;
        p.name = "Default";
        return p;
    }();
    std::vector<CmddataEntry> entries;
    std::size_t changedCount = 0, alreadyCount = 0;
    std::size_t addCount = 0, updateCount = 0, removeCount = 0;
    std::size_t lockedCount = 0, staleCount = 0;
    bool canApply = false;
    bool canUndo = false, canRedo = false;              // profile
    bool canSessionUndo = false, canSessionRedo = false;
    cmddata::BatchResult batch;
    std::string batchOp;
    cmddata::ImportResult importResult;
    cmddata::MacroProposal proposal;
    std::string previewText;
    std::string reportText;
    int reportFormat = 0;
    std::vector<cmddata::CommandLine> expansion;
    std::string expansionSource;
    std::string renderName;
    std::string renderText;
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

    // ---- park (pri 50 overlay, adopted by the output frame) ----
    // False (no change) for unknown fixture/attribute, non-finite value
    // or unknown source; value clamped 0..1. Park never writes the
    // programmer/cues; unpark reveals the layers below unchanged.
    bool parkAttribute(int fixtureId, const std::string& attribute,
                       double v01, const std::string& source = "manual");
    bool unparkAttribute(int fixtureId, const std::string& attribute);
    int unparkFixture(int fixtureId);   // entries removed
    void clearPark();
    [[nodiscard]] std::optional<double> parkValue(
        int fixtureId, const std::string& attribute) const;
    [[nodiscard]] std::size_t parkCount() const { return parkEntries_.size(); }
    [[nodiscard]] std::size_t parkActiveCount() const;
    [[nodiscard]] std::vector<ParkEntry> parkEntries() const;
    [[nodiscard]] std::string parkStateJson() const;

    // ---- highlight/solo (pri 45 overlay, adopted by the output frame) ----
    // Atomic: false (no change, no version bump) for unknown mode,
    // non-finite/out-of-range levels, >512 selection entries, duplicate
    // or non-positive ids, step outside [-1, selection size), or an
    // active mode with empty selection. Selection ids need not be
    // patched (inactive, counted). Identical state is a no-op success.
    // Never writes programmer/cues; off reveals layers below unchanged.
    bool setHighlight(const std::string& mode,
                      const std::vector<int>& selection, int step,
                      double level, double othersFactor);
    void clearHighlight();
    [[nodiscard]] bool highlightActive() const {
        return highlightMode_ != HighlightMode::Off;
    }
    [[nodiscard]] HighlightState highlightState() const;
    [[nodiscard]] std::string highlightStateJson() const;

    // ---- fx snapshot (pri 35 layer, adopted by the output frame) ----
    // Atomic replace (adopt/update): false (no change, no version bump)
    // for an empty/oversized entry list, duplicate identity, unknown
    // fixture/attribute, non-finite or out-of-range value/phase, or an
    // unknown source. Identical state is a no-op success. Never writes
    // programmer/cues/effects; clearing reveals layers below unchanged.
    bool adoptFxSnapshot(const std::vector<FxSnapshotEntry>& entries,
                         const std::string& source = "fx2",
                         double phase = 0.0);
    void clearFxSnapshot();
    [[nodiscard]] bool fxSnapshotActive() const {
        return !fxSnapshotEntries_.empty();
    }
    [[nodiscard]] std::optional<double> fxSnapshotValue(
        int fixtureId, const std::string& attribute) const;
    [[nodiscard]] std::size_t fxSnapshotCount() const {
        return fxSnapshotEntries_.size();
    }
    [[nodiscard]] std::size_t fxSnapshotActiveCount() const;
    [[nodiscard]] FxSnapshotState fxSnapshotState() const;
    [[nodiscard]] std::string fxSnapshotStateJson() const;

    // ---- sneak/release (pri 38 transition layer, virtual clock) ----
    // Preview captures from/base exactly as start would (phase
    // "preview" in the returned state); it renders the current
    // virtual instant first so the base is never a stale frame, but
    // advances no time and changes no show state or version.
    // Start is atomic: false (no change, no version bump) for empty/
    // oversized/duplicate/non-positive or unpatched targets, unknown
    // scope/curve, duration outside 0..60, stagger outside 0..5, no
    // programmer values in scope on the targets, or a sneak already
    // running. Scope/curve/duration/stagger semantics mirror the
    // sneak core (all|dimmer|position|color|beam;
    // linear|smooth|ease-in|ease-out).
    [[nodiscard]] std::optional<SneakState> previewSneak(
        const std::vector<int>& targets, const std::string& scope,
        const std::string& curve, double duration, double stagger);
    bool startSneak(const std::vector<int>& targets,
                    const std::string& scope, const std::string& curve,
                    double duration, double stagger);
    bool cancelSneak();    // freeze sample into programmer; running only
    bool completeSneak();  // reveal underlying now; running only
    bool sneakUndo();
    bool sneakRedo();
    [[nodiscard]] bool sneakRunning() const {
        return sneakPhase_ == SneakPhase::Running;
    }
    [[nodiscard]] SneakState sneakState() const;
    [[nodiscard]] std::string sneakStateJson() const;
    // Preview serialised in the sneakStateJson shape (phase
    // "preview"); nullopt when start would be refused.
    [[nodiscard]] std::optional<std::string> sneakPreviewJson(
        const std::vector<int>& targets, const std::string& scope,
        const std::string& curve, double duration, double stagger);
    // Current sampled value of a captured entry (running/cancelled/
    // completed), nullopt when not captured.
    [[nodiscard]] std::optional<double> sneakValue(
        int fixtureId, const std::string& attribute) const;

    // ---- blind programmer session (no layer; apply -> programmer) ----
    // Capture snapshots every current programmer identity (including
    // unpatched ones, counted inactive) as base + blind buffer.
    // Re-capture rebases onto the current programmer. Always succeeds
    // (an empty programmer captures an empty session to edit into).
    bool blindCapture();
    // Edit the blind buffer only; live output/programmer untouched.
    // False (no change) without a session, for a non-finite or
    // out-of-range value (strict, never clamped), or for a new
    // identity that is not a patched slot. Editing an existing
    // inactive (unpatched) entry is allowed. Identical = no-op.
    bool blindSet(int fixtureId, const std::string& attribute, double v01);
    bool blindRemove(int fixtureId, const std::string& attribute);
    bool blindReset();  // blind buffer back to captured base
    bool blindSetStrategy(const std::string& strategy);
    // Explicit per-attribute resolution; side live|blind. The entry
    // must currently differ blind vs live (resolving a non-diff is
    // refused, as in the blinddiff core).
    bool blindResolve(int fixtureId, const std::string& attribute,
                      const std::string& side);
    int blindResolveAll(const std::string& side);  // diffs resolved, -1 bad side
    // Atomic merge into the programmer (pri 40), session identities
    // only; false while conflicts are unresolved or no session.
    bool blindApply();
    bool blindDiscard();  // close session without applying
    bool blindUndo();
    bool blindRedo();
    [[nodiscard]] bool blindCaptured() const { return blindCaptured_; }
    [[nodiscard]] BlindState blindState() const;
    [[nodiscard]] std::string blindStateJson() const;
    // Blind buffer value of a session identity (nullopt: not in
    // session or blind-absent; use blindState() to distinguish).
    [[nodiscard]] std::optional<double> blindValue(
        int fixtureId, const std::string& attribute) const;

    // ---- align/fan/phase programmer session (no layer) ----
    // Capture replaces any session (undoable), no preview. Atomic:
    // false (no change, no bump) for empty/>512 rows, duplicate or
    // non-positive ids, bad attribute, a fixture without the
    // attribute slot patched, or grid coords outside 0..1.
    bool alignFanCapture(const std::string& attribute,
                         const std::vector<AlignFanCaptureRow>& rows);
    // Preview via the progtools core from the live programmer.
    bool alignFanOp(const std::string& op, double a, double b,
                    std::uint32_t seed);
    bool alignFanClearPreview();  // keep capture, drop preview/phase
    bool alignFanApply();         // atomic pri-40 changed-rows write
    bool alignFanDiscard();       // close session without applying
    bool alignFanUndo();
    bool alignFanRedo();
    [[nodiscard]] bool alignFanCaptured() const { return alignFanCaptured_; }
    [[nodiscard]] AlignFanState alignFanState() const;
    [[nodiscard]] std::string alignFanStateJson() const;
    // Preview value of a session row (nullopt: not in session, no
    // preview, or phase preview).
    [[nodiscard]] std::optional<double> alignFanPreviewValue(
        int fixtureId) const;

    // ---- home/default session (no layer; apply -> programmer) ----
    // Registry: strict values 0..1 (never clamped), attribute
    // A-Z0-9_ max 64, cap 256; identical edit is a no-op success.
    // Any registry change invalidates an open preview.
    bool homeSetDefault(const std::string& attribute, double v01);
    bool homeRemoveDefault(const std::string& attribute);
    bool homeResetDefaults();
    [[nodiscard]] std::map<std::string, double> homeDefaults() const {
        return homeDefaults_;
    }
    [[nodiscard]] std::optional<double> homeDefaultValue(
        const std::string& attribute) const;
    // Capture ordered selection + scope and preview from live.
    // Atomic: false for empty/>512/duplicate/non-positive/unpatched
    // selection, unknown scope, or >8192 preview rows.
    bool homeCapture(const std::vector<int>& selection,
                     const std::string& scope);
    // Recompute preview from live (may change scope, refreshes base).
    bool homePreview(const std::string& scope);
    bool homeClearPreview();
    bool homeApply();    // atomic pri-40 changed-rows write
    bool homeDiscard();  // close session (registry kept)
    bool homeUndo();
    bool homeRedo();
    [[nodiscard]] bool homeCaptured() const { return homeCaptured_; }
    [[nodiscard]] HomeState homeState() const;
    [[nodiscard]] std::string homeStateJson() const;
    [[nodiscard]] std::optional<double> homePreviewValue(
        int fixtureId, const std::string& attribute) const;

    // ---- clone session (no layer; apply -> programmer) ----
    // Capture source + ordered targets + scope + mode, preview from
    // live. Atomic refusals mirror homeCapture (source/targets must
    // be patched at capture; later unpatch = inactive, counted).
    bool cloneCapture(int source, const std::vector<int>& targets,
                      const std::string& scope, const std::string& mode);
    bool clonePreview(const std::string& scope, const std::string& mode);
    bool cloneClearPreview();
    bool cloneApply();
    bool cloneDiscard();
    bool cloneUndo();
    bool cloneRedo();
    [[nodiscard]] bool cloneCaptured() const { return cloneCaptured_; }
    [[nodiscard]] CloneState cloneState() const;
    [[nodiscard]] std::string cloneStateJson() const;
    [[nodiscard]] std::optional<double> clonePreviewValue(
        int fixtureId, const std::string& attribute) const;

    // ---- progdata profile + stored->live session (no layer) ----
    // Registry/stored edits are atomic candidate commits (see
    // ProgdataState for validation/caps); identical edits are no-op
    // successes. Add refuses an existing id, replace/remove refuse
    // a missing id. Template apply writes STORED values only.
    bool progdataAddGroup(const std::string& id, const std::string& name,
                          const std::vector<int>& fixtures);
    bool progdataReplaceGroup(const std::string& id,
                              const std::string& name,
                              const std::vector<int>& fixtures);
    bool progdataRemoveGroup(const std::string& id);
    bool progdataAddSelection(const std::string& id,
                              const std::string& name,
                              const std::vector<int>& fixtures);
    bool progdataReplaceSelection(const std::string& id,
                                  const std::string& name,
                                  const std::vector<int>& fixtures);
    bool progdataRemoveSelection(const std::string& id);
    bool progdataAddTemplate(
        const std::string& id, const std::string& name,
        const std::map<std::string, int>& values);
    bool progdataReplaceTemplate(
        const std::string& id, const std::string& name,
        const std::map<std::string, int>& values);
    bool progdataRemoveTemplate(const std::string& id);
    // CP366 semantics: template -> stored programmer values only,
    // never the live programmer/output. Empty fixture set, empty
    // template or missing ids refuse atomically.
    bool progdataApplyTemplateToStored(const std::string& templateId,
                                       const std::vector<int>& fixtures);
    bool progdataApplyTemplateGroupToStored(const std::string& templateId,
                                            const std::string& groupId);
    bool progdataApplyTemplateSelectionToStored(
        const std::string& templateId, const std::string& selectionId);
    bool progdataSetStoredValue(int fixtureId,
                                const std::string& attribute, int value);
    bool progdataRemoveStoredValue(int fixtureId,
                                   const std::string& attribute);
    bool progdataClearStoredValues();
    bool progdataSetProfileName(const std::string& name);
    // Whole-profile LUMEN-PROGDATA codec import/export. Import is
    // parse -> canonicalize/validate -> single commit (atomic);
    // export is the canonical codec of the engine profile.
    bool progdataImportProfile(const std::string& encoded);
    [[nodiscard]] std::string progdataExportProfile() const;
    [[nodiscard]] const progdata::Profile& progdataProfile() const {
        return progdataProfile_;
    }
    // Search view parameters (core search semantics; -1 = no
    // filter, sort 0 id | 1 name | 2 fixture count). View only:
    // not undoable, not persisted.
    bool progdataSearchGroups(const std::string& text, int fixture,
                              int minCount, int maxCount, int sortIdx,
                              bool descending);
    bool progdataSearchSelections(const std::string& text, int fixture,
                                  int minCount, int maxCount, int sortIdx,
                                  bool descending);
    // Stored->live session (explicit transfer, pri 40 on apply).
    bool progdataCaptureStored();  // refuses empty stored values
    bool progdataPreview();        // recompute from current stored
    bool progdataClearPreview();
    bool progdataApply();  // atomic pri-40 changed writable rows
    bool progdataDiscard();
    bool progdataSessionUndo();
    bool progdataSessionRedo();
    bool progdataUndo();  // profile domain
    bool progdataRedo();
    [[nodiscard]] bool progdataCaptured() const {
        return progdataCaptured_;
    }
    [[nodiscard]] ProgdataState progdataState() const;
    [[nodiscard]] std::string progdataStateJson() const;
    [[nodiscard]] std::optional<double> progdataPreviewValue(
        int fixtureId, const std::string& attribute) const;

    // ---- attrdata profile + stored->live session (no layer) ----
    // Registry edits are atomic candidate commits (see
    // AttrdataState for validation/caps); identical edits are
    // no-op successes. Set attribute is an upsert (CP369);
    // add color/preset/template refuse an existing id/name,
    // replace/remove refuse a missing one. Preset/template save
    // captures named registry attributes by id list.
    bool attrdataSetAttribute(const attrdata::Attribute& attribute);
    bool attrdataRemoveAttribute(const std::string& id);
    bool attrdataClearAttributes();
    bool attrdataAddColor(const std::string& name,
                          const attrdata::Color& color);
    bool attrdataReplaceColor(const std::string& name,
                              const attrdata::Color& color);
    bool attrdataRemoveColor(const std::string& name);
    // CP369 semantics: stored registry only, never live/output.
    bool attrdataApplyColorToStored(const std::string& name,
                                    const std::string& attributeId);
    bool attrdataSavePreset(const std::string& id,
                            const std::string& name,
                            const std::vector<std::string>& attributeIds);
    bool attrdataReplacePreset(
        const std::string& id, const std::string& name,
        const std::vector<std::string>& attributeIds);
    bool attrdataRemovePreset(const std::string& id);
    bool attrdataApplyPresetToStored(const std::string& id);
    bool attrdataSaveTemplate(
        const std::string& id, const std::string& name,
        const std::vector<std::string>& attributeIds);
    bool attrdataReplaceTemplate(
        const std::string& id, const std::string& name,
        const std::vector<std::string>& attributeIds);
    bool attrdataRemoveTemplate(const std::string& id);
    bool attrdataApplyTemplateToStored(const std::string& id);
    bool attrdataSetProfileName(const std::string& name);
    // Core LUMEN-ATTRDATA codec (name + attribute registry only;
    // colors/catalogs are kept). Import is parse -> canonicalize/
    // validate -> single commit (atomic).
    bool attrdataImportProfile(const std::string& encoded);
    [[nodiscard]] std::string attrdataExportProfile() const;
    [[nodiscard]] const AttrdataProfile& attrdataProfile() const {
        return attrdataProfile_;
    }
    // Search view parameters (core search semantics). View only:
    // not undoable, not persisted. kindIdx -1 any | 0 scalar |
    // 1 color | 2 beam | 3 depth; sortIdx 0 id | 1 label | 2 kind.
    bool attrdataSearchAttributes(const std::string& text, int kindIdx,
                                  int sortIdx, bool descending);
    bool attrdataSearchColors(const std::string& text, bool descending);
    bool attrdataSearchPresets(const std::string& text, bool descending);
    // Stored->live session (explicit transfer, pri 40 on apply).
    bool attrdataCapture(const std::vector<int>& selection);
    bool attrdataPreview();  // recompute from current stored data
    bool attrdataClearPreview();
    bool attrdataApply();  // atomic pri-40 changed writable rows
    bool attrdataDiscard();
    bool attrdataSessionUndo();
    bool attrdataSessionRedo();
    bool attrdataUndo();  // profile domain
    bool attrdataRedo();
    [[nodiscard]] bool attrdataCaptured() const {
        return attrdataCaptured_;
    }
    [[nodiscard]] AttrdataState attrdataState() const;
    [[nodiscard]] std::string attrdataStateJson() const;
    [[nodiscard]] std::optional<double> attrdataPreviewValue(
        int fixtureId, const std::string& attribute) const;


    // ---- paldata profile + palette->live session (no layer) ----
    // Registry edits are atomic candidate commits (see
    // PaldataState for caps); identical edits are no-op successes.
    // Add/instantiate/duplicate refuse an existing id,
    // replace/remove/rename/move refuse a missing (or locked) one
    // per CP402 core semantics.
    bool paldataAddPalette(const paldata::Palette& palette);
    bool paldataReplacePalette(const paldata::Palette& palette);
    bool paldataRemovePalette(const std::string& id);
    bool paldataInstantiatePreset(const std::string& key,
                                  const std::string& newId);
    bool paldataSetLocked(const std::string& id, bool value);
    bool paldataSetFavorite(const std::string& id, bool value);
    bool paldataSetNote(const std::string& id, const std::string& note);
    bool paldataMovePalette(const std::string& id, int newIndex);
    bool paldataRenamePalette(const std::string& id,
                              const std::string& newId);
    bool paldataDuplicatePalette(const std::string& id,
                                 const std::string& newId);
    // Template prototype is copied from a registry palette (name
    // becomes the template + prototype name, slug id uniquified).
    bool paldataAddTemplate(const std::string& name,
                            const std::string& paletteId);
    bool paldataInstantiateTemplate(const std::string& name,
                                    const std::string& newId);
    bool paldataRemoveTemplate(const std::string& name);
    bool paldataRenameTemplate(const std::string& name,
                               const std::string& newName);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock.
    // Result counts land in PaldataState.batch (transient).
    bool paldataBatch(const std::vector<std::string>& ids,
                      const std::string& op,
                      const std::string& valueText, int valueInt);
    bool paldataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN-PALDATA codec (palette registry only; templates/
    // teach/saved searches are kept). policy 0 reject|1 skip|
    // 2 replace-unlocked|3 rename-incoming. Atomic commit.
    bool paldataImportData(const std::string& encoded, int policy);
    [[nodiscard]] std::string paldataExportData() const;
    bool paldataSetProfileName(const std::string& name);
    [[nodiscard]] const PaldataProfile& paldataProfile() const {
        return paldataProfile_;
    }
    // Search view parameters (core search semantics). View only:
    // not undoable, not persisted. sortIdx 0 id|1 name|2 stops|
    // 3 registry|4 favorite.
    bool paldataSearch(const std::string& text,
                       const std::vector<std::string>& tags, int sortIdx,
                       bool descending, bool favoritesOnly,
                       bool lockedOnly);
    bool paldataSaveSearch(const std::string& name);
    bool paldataApplySavedSearch(const std::string& name);
    bool paldataDeleteSavedSearch(const std::string& name);
    // AI hooks (CP402): propose/preview are transient, apply is a
    // validated profile commit (undoable), teach edits the
    // persisted teach feedback. Palettes never drive fixtures
    // except through the explicit session below.
    bool paldataPropose(const std::string& mood,
                        const std::vector<std::string>& tags,
                        int stopCount, bool cyclic, int interpolation);
    bool paldataPreviewProposal(const std::string& paletteId);
    bool paldataApplyProposal(const std::string& paletteId);
    bool paldataTeach(int mode);  // 0 accept|1 reject|2 edit
    // Palette->live session (explicit transfer, pri 40 on apply).
    bool paldataCapture(const std::vector<int>& selection,
                        const std::string& paletteId, double offset,
                        double spread, bool reverse);
    bool paldataPreview();  // recompute from current stored palette
    bool paldataClearPreview();
    bool paldataApply();  // atomic pri-40 changed rows
    bool paldataDiscard();
    bool paldataSessionUndo();
    bool paldataSessionRedo();
    bool paldataUndo();  // profile domain
    bool paldataRedo();
    [[nodiscard]] bool paldataCaptured() const {
        return paldataCaptured_;
    }
    [[nodiscard]] PaldataState paldataState() const;
    [[nodiscard]] std::string paldataStateJson() const;
    [[nodiscard]] std::optional<double> paldataPreviewValue(
        int fixtureId, const std::string& attribute) const;


    // ---- macrodata profile + inert macro-library layer ----
    // Registry edits are atomic candidate commits (see
    // MacrodataState for caps); identical edits are no-op successes.
    bool macrodataAddMacro(const macrodata::Macro& macro);
    bool macrodataReplaceMacro(const macrodata::Macro& macro);
    bool macrodataRemoveMacro(const std::string& id);
    bool macrodataSetEnabled(const std::string& id, bool value);
    bool macrodataSetLocked(const std::string& id, bool value);
    bool macrodataSetFavorite(const std::string& id, bool value);
    bool macrodataSetNote(const std::string& id,
                          const std::string& note);
    bool macrodataMoveMacro(const std::string& id, int newIndex);
    bool macrodataRenameMacro(const std::string& id,
                              const std::string& newId);
    bool macrodataDuplicateMacro(const std::string& id,
                                 const std::string& newId);
    bool macrodataAddTemplate(const std::string& templateId,
                              const std::string& name,
                              const std::string& macroId);
    bool macrodataInstantiateTemplate(const std::string& templateId,
                                      const std::string& newId);
    bool macrodataRemoveTemplate(const std::string& templateId);
    bool macrodataRenameTemplate(const std::string& templateId,
                                 const std::string& newName);
    bool macrodataApplyPreset(const std::string& presetId, bool replace);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|enable.
    bool macrodataBatch(const std::vector<std::string>& ids,
                        const std::string& op,
                        const std::string& valueText, int valueInt);
    bool macrodataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN-MACRO-PROFILE codec (macro registry only;
    // templates/presets/teach/searches kept). policy 0 reject|
    // 1 skip|2 replace-unlocked|3 rename-incoming. Atomic commit.
    bool macrodataImportData(const std::string& encoded, int policy);
    [[nodiscard]] std::string macrodataExportData() const;
    bool macrodataSetProfileName(const std::string& name);
    [[nodiscard]] const MacrodataProfile& macrodataProfile() const {
        return macrodataProfile_;
    }
    [[nodiscard]] const std::vector<macrodata::Macro>&
    macrodataLive() const { return macrodataLive_; }
    // Search view (core Query semantics). View only: not undoable,
    // not persisted. sortIdx 0 id|1 name|2 trigger_count|3 registry|
    // 4 favorite; enabledFilter -1 any|0 disabled|1 enabled.
    bool macrodataSearch(const std::string& text,
                         const std::string& tag, int enabledFilter,
                         int sortIdx, bool descending,
                         bool favoritesOnly, bool lockedOnly);
    bool macrodataSaveSearch(const std::string& name);
    bool macrodataApplySavedSearch(const std::string& name);
    bool macrodataDeleteSavedSearch(const std::string& name);
    // AI hooks (CP404): propose/preview transient, apply is a
    // validated profile commit (undoable), teach edits persisted
    // teach feedback. Proposals are data, never executed.
    bool macrodataPropose(const std::string& purpose,
                          const std::vector<std::string>& tags,
                          int triggerCount, bool enabled);
    bool macrodataPreviewProposal(const std::string& macroId);
    bool macrodataApplyProposal(const std::string& macroId);
    bool macrodataTeach(int mode);  // 0 accept|1 reject|2 edit
    // Profile->live session (explicit transfer to the declared
    // inert macro-library layer; programmer/output untouched).
    bool macrodataCapture();
    bool macrodataPreview();
    bool macrodataClearPreview();
    bool macrodataApply();  // atomic, stale/locked-guarded
    bool macrodataDiscard();
    bool macrodataSessionUndo();
    bool macrodataSessionRedo();
    bool macrodataUndo();  // profile domain
    bool macrodataRedo();
    [[nodiscard]] bool macrodataCaptured() const {
        return macrodataCaptured_;
    }
    [[nodiscard]] MacrodataState macrodataState() const;
    [[nodiscard]] std::string macrodataStateJson() const;

    // ---- teachdata profile + inert teach-library layer ----
    // Registry edits are atomic candidate commits (see
    // TeachdataState for caps); identical edits are no-op
    // successes. setExample mirrors the CP393 core C API editor:
    // existing identity/history fields (locked/builtin/
    // updatedDay/usageCount) are preserved, a changed source on
    // an existing example is refused, and a builtin example can
    // only stay an exact factory template (provenance guard).
    bool teachdataSetExample(const teachdata::Example& example);
    bool teachdataRemoveExample(const std::string& id);
    bool teachdataMoveExample(const std::string& id, int newIndex);
    bool teachdataDuplicateExample(const std::string& id,
                                   const std::string& newId);
    bool teachdataSetLocked(const std::string& id, bool value);
    bool teachdataSetFavorite(const std::string& id, bool value);
    bool teachdataLoadTemplates();
    bool teachdataInstantiateTemplate(const std::string& templateId,
                                      const std::string& newId,
                                      const std::string& name, int day);
    bool teachdataRecordUse(const std::string& id, int day);
    // Teach feedback on one example (mode 0 accept|1 reject|
    // 2 edit): core feedback + persisted counters, undoable.
    bool teachdataTeachFeedback(const std::string& id, int mode);
    // AI intent preview (transient): proposeApply /
    // proposeForSituation, physical output blocked. Refreshed
    // after every profile commit/undo so it never describes a
    // stale state as current.
    bool teachdataPreviewExample(const std::string& id);
    bool teachdataPreviewSituation(const std::string& situation,
                                   int minRating);
    // AI apply hook: validated undoable intent recording usage
    // only (core applyIntent); rejected/locked/missing/bad day
    // refused with no mutation, output stays blocked.
    bool teachdataApplyIntent(const std::string& id, int day);
    // op: favorite|unfavorite|add-tag|remove-tag|move-session|
    // rating|prefix-name|delete (locked-safe core batch).
    bool teachdataBatch(const std::vector<std::string>& ids,
                        const std::string& op,
                        const std::string& valueText, int valueInt);
    bool teachdataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN-TEACHDATA/1 codec (example registry only;
    // teach counters/saved searches kept, imported counters do
    // not exist). policy 0 skip|1 replace|2 rename-incoming.
    // All-or-nothing parse + builtin provenance guard.
    bool teachdataImportData(const std::string& encoded, int policy);
    [[nodiscard]] std::string teachdataExportData() const;
    bool teachdataSetProfileName(const std::string& name);
    [[nodiscard]] const TeachdataProfile& teachdataProfile() const {
        return teachdataProfile_;
    }
    [[nodiscard]] const std::vector<teachdata::Example>&
    teachdataLive() const { return teachdataLive_; }
    // Search view (core Filter semantics). View only: not
    // undoable, not persisted. situation/feedback "" = any;
    // sortIdx 0 registry|1 name|2 situation|3 rating|4 energy|
    // 5 updated|6 usage.
    bool teachdataSearch(const std::string& text,
                         const std::string& tag,
                         const std::string& session,
                         const std::string& situation,
                         const std::string& feedback,
                         bool favoritesOnly, bool templatesOnly,
                         bool builtinOnly, int minRating,
                         double minEnergy, double maxEnergy,
                         int sortIdx, bool descending);
    bool teachdataSaveSearch(const std::string& name);
    bool teachdataApplySavedSearch(const std::string& name);
    bool teachdataDeleteSavedSearch(const std::string& name);
    // Profile->live session (explicit transfer to the declared
    // inert teach-library layer; programmer/output untouched,
    // no intent/inference executed).
    bool teachdataCapture();
    bool teachdataPreview();
    bool teachdataClearPreview();
    bool teachdataApply();  // atomic, stale/locked-guarded
    bool teachdataDiscard();
    bool teachdataSessionUndo();
    bool teachdataSessionRedo();
    bool teachdataUndo();  // profile domain
    bool teachdataRedo();
    [[nodiscard]] bool teachdataCaptured() const {
        return teachdataCaptured_;
    }
    [[nodiscard]] TeachdataState teachdataState() const;
    [[nodiscard]] std::string teachdataStateJson() const;

    // ---- userdata profile + inert user-library layer ----
    // Registry edits are atomic candidate commits (see
    // UserdataState for caps); identical edits are no-op
    // successes. setProfile/setTemplate mirror the S27.91 core
    // C API editor (existing locked/favorite/note preserved on
    // profile edit; credential-like preference keys refused by
    // the core). No login/auth, no current operator/locale/theme.
    bool userdataSetProfile(const userdata::Profile& profile);
    bool userdataRemoveProfile(const std::string& id);
    bool userdataSetTemplate(
        const userdata::ProfileTemplate& value);
    bool userdataRemoveTemplate(const std::string& id);
    bool userdataApplyTemplate(const std::string& profileId,
                               const std::string& templateId);
    bool userdataSetSession(const userdata::Session& session);
    bool userdataRemoveSession(const std::string& id);
    bool userdataPreviewProfileCodec(const std::string& id);
    bool userdataSetLocked(const std::string& id, bool value);
    bool userdataSetFavorite(const std::string& id, bool value);
    bool userdataSetNote(const std::string& id,
                         const std::string& note);
    bool userdataMoveProfile(const std::string& id, int newIndex);
    bool userdataRenameProfile(const std::string& id,
                               const std::string& newId);
    bool userdataDuplicateProfile(const std::string& id,
                                  const std::string& newId);
    bool userdataAddTemplateFromProfile(
        const std::string& templateId, const std::string& name,
        const std::string& profileId);
    bool userdataRenameTemplate(const std::string& templateId,
                                const std::string& newName);
    bool userdataInstantiateTemplate(
        const std::string& templateId,
        const std::string& profileId,
        const std::string& displayName);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    // set-locale|set-theme (locked/referenced-safe core batch).
    bool userdataBatch(const std::vector<std::string>& ids,
                       const std::string& op,
                       const std::string& valueText, int valueInt);
    bool userdataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN-USERDATA-2/1 codec (Store only; Teach/saved
    // searches kept on import, imported ones do not exist).
    // importData replaces the Store; policy 0 reject|1 skip|
    // 2 replace-unlocked|3 rename-incoming merges atomically.
    bool userdataImportData(const std::string& encoded);
    bool userdataImportPolicy(const std::string& encoded,
                              int policy);
    [[nodiscard]] std::string userdataExportData() const;
    bool userdataSetProfileName(const std::string& name);
    [[nodiscard]] const UserdataProfile& userdataProfile() const {
        return userdataProfile_;
    }
    [[nodiscard]] const userdata::Store& userdataLive() const {
        return userdataLive_;
    }
    // Search view (core ProfileFilter semantics). View only: not
    // undoable, not persisted. sortIdx 0 id|1 name|2 locale|
    // 3 registry|4 favorite|5 theme.
    bool userdataSearch(const std::string& text,
                        const std::string& locale,
                        const std::string& tag, int sortIdx,
                        bool descending, bool favoritesOnly,
                        bool lockedOnly, bool hasSessionsOnly);
    bool userdataSaveSearch(const std::string& name);
    bool userdataApplySavedSearch(const std::string& name);
    bool userdataDeleteSavedSearch(const std::string& name);
    // AI profile hooks (transient proposal; apply is a validated
    // profile-domain commit only: no login, no credential, no
    // session record created, never applied to the live layer
    // automatically). teach mode 0 accept|1 reject|2 edit;
    // reject records the proposal signature (persisted).
    bool userdataPropose(const std::string& purpose,
                         const std::vector<std::string>& tags,
                         bool favorite,
                         const std::string& locale);
    bool userdataPreviewProposal(const std::string& profileId);
    bool userdataApplyProposal(const std::string& profileId);
    bool userdataTeachFeedback(int mode);
    // Profile->live session (explicit transfer to the declared
    // inert user-library layer; programmer/output/current
    // operator untouched, no auth performed).
    bool userdataCapture();
    bool userdataPreview();
    bool userdataClearPreview();
    bool userdataApply();  // atomic, stale/locked-guarded
    bool userdataDiscard();
    bool userdataSessionUndo();
    bool userdataSessionRedo();
    bool userdataUndo();  // profile domain
    bool userdataRedo();
    [[nodiscard]] bool userdataCaptured() const {
        return userdataCaptured_;
    }
    [[nodiscard]] UserdataState userdataState() const;
    [[nodiscard]] std::string userdataStateJson() const;

    // ---- tcdata profile + inert timecode-library layer ----
    // Registry edits are atomic candidate commits (see
    // TcdataState for caps); identical edits are no-op successes.
    // setCue/setTemplate mirror the S23.91 core C API editor
    // (existing locked/favorite/note preserved). The encode
    // profile is catalog metadata: no device/source/clock is
    // read, enabled cues fire nothing. requestOutput(true) is
    // always refused by the interlock (TX OFF).
    bool tcdataSetEncodeProfilePreset(const std::string& name);
    bool tcdataSetEncodeProfile(int fpsNum, int fpsDen,
                                bool dropFrame);
    bool tcdataSetCue(const tcdata::Cue& cue);
    bool tcdataRemoveCue(const std::string& id);
    // User template id, or preset name opening|intermission|
    // finale (core C API semantics); creates a stored cue only.
    bool tcdataApplyTemplate(const std::string& templateName,
                             const std::string& cueId);
    bool tcdataSetLocked(const std::string& id, bool value);
    bool tcdataSetFavorite(const std::string& id, bool value);
    bool tcdataSetNote(const std::string& id,
                       const std::string& note);
    bool tcdataSetTags(const std::string& id,
                       const std::vector<std::string>& tags);
    bool tcdataMoveCue(const std::string& id, int newIndex);
    bool tcdataRenameCue(const std::string& id,
                         const std::string& newId);
    bool tcdataDuplicateCue(const std::string& id,
                            const std::string& newId);
    bool tcdataSetTemplate(const tcdata::CueTemplate& value);
    bool tcdataRemoveTemplate(const std::string& id);
    bool tcdataRenameTemplate(const std::string& templateId,
                              const std::string& newName);
    bool tcdataAddTemplateFromCue(const std::string& templateId,
                                  const std::string& name,
                                  const std::string& cueId);
    // op: delete|add-tag|remove-tag|prefix-label|favorite|lock|
    // enable|disable|shift-seconds (locked-safe core batch;
    // enable/disable only flips the catalog flag).
    bool tcdataBatch(const std::vector<std::string>& ids,
                     const std::string& op,
                     const std::string& valueText, int valueInt);
    bool tcdataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN-TCDATA/2/1 codec (CueRegistry only; Teach/saved
    // searches kept on import, imported ones do not exist).
    // importData replaces the registry; policy 0 reject|1 skip|
    // 2 replace-unlocked|3 rename-incoming merges atomically.
    bool tcdataImportData(const std::string& encoded);
    bool tcdataImportPolicy(const std::string& encoded,
                            int policy);
    [[nodiscard]] std::string tcdataExportData() const;
    bool tcdataSetProfileName(const std::string& name);
    bool tcdataRequestOutput(bool enabled);
    [[nodiscard]] const TcdataProfile& tcdataProfile() const {
        return tcdataProfile_;
    }
    [[nodiscard]] const tcdata::CueRegistry& tcdataLive() const {
        return tcdataLive_;
    }
    // Search view (core CueFilter semantics). View only: not
    // undoable, not persisted. enabledIdx -1 any|0 disabled|
    // 1 enabled; from/through "" = unbounded, else timecode text
    // at the encode profile; sortIdx 0 id|1 label|2 timecode|
    // 3 registry|4 favorite.
    bool tcdataSearch(const std::string& text, int enabledIdx,
                      const std::string& fromText,
                      const std::string& throughText,
                      const std::vector<std::string>& tags,
                      int sortIdx, bool descending,
                      bool favoritesOnly, bool lockedOnly);
    bool tcdataSaveSearch(const std::string& name);
    bool tcdataApplySavedSearch(const std::string& name);
    bool tcdataDeleteSavedSearch(const std::string& name);
    // AI cue hooks (transient proposal; apply is a validated
    // profile-domain commit only: no cue fired, never applied
    // to the live catalog automatically). teach mode 0 accept|
    // 1 reject|2 edit; reject records the proposal signature
    // (persisted).
    bool tcdataPropose(const std::string& purpose,
                       const std::vector<std::string>& tags,
                       bool favorite);
    bool tcdataPreviewProposal(const std::string& cueId);
    bool tcdataApplyProposal(const std::string& cueId);
    bool tcdataTeachFeedback(int mode);
    // Profile->live session (explicit transfer to the declared
    // inert timecode-library layer; programmer/cue/playback/
    // output untouched, no clock/source/device read).
    bool tcdataCapture();
    bool tcdataPreview();
    bool tcdataClearPreview();
    bool tcdataApply();  // atomic, stale/locked-guarded
    bool tcdataDiscard();
    bool tcdataSessionUndo();
    bool tcdataSessionRedo();
    bool tcdataUndo();  // profile domain
    bool tcdataRedo();
    [[nodiscard]] bool tcdataCaptured() const {
        return tcdataCaptured_;
    }
    [[nodiscard]] TcdataState tcdataState() const;
    [[nodiscard]] std::string tcdataStateJson() const;

    // ---- beatdata profile + inert beat-library layer ----
    // Catalog edits are atomic candidate commits (see
    // BeatdataState for caps); identical edits are no-op
    // successes. setProfile mirrors the S22.91 core C API
    // editor (metadata edit preserves grids/locked/favorite);
    // setPreset preserves locked/favorite/note. Grids are
    // catalog data: no audio device/file is read or analysed,
    // no playback exists. requestOutput(true) is always
    // refused by the interlock (TX OFF).
    bool beatdataSetProfile(const std::string& id,
                            const std::string& title,
                            const std::string& artist,
                            std::int64_t durationMs,
                            const std::vector<std::string>& tags,
                            const std::string& notes);
    bool beatdataRemoveProfile(const std::string& id);
    bool beatdataSetGrid(const std::string& profileId,
                         const beatdata::BeatGrid& grid);
    bool beatdataRemoveGrid(const std::string& profileId,
                            const std::string& gridId);
    bool beatdataSetPreset(const beatdata::BeatGridPreset& value);
    bool beatdataRemovePreset(const std::string& id);
    // Stored grid only: no audio is analysed or played.
    bool beatdataApplyPreset(const std::string& profileId,
                             const std::string& presetId,
                             const std::string& gridId);
    bool beatdataSetLocked(const std::string& id, bool value);
    bool beatdataSetFavorite(const std::string& id, bool value);
    bool beatdataSetNote(const std::string& id,
                         const std::string& note);
    bool beatdataSetTags(const std::string& id,
                         const std::vector<std::string>& tags);
    bool beatdataMoveProfile(const std::string& id, int newIndex);
    bool beatdataRenameProfile(const std::string& id,
                               const std::string& newId);
    bool beatdataDuplicateProfile(const std::string& id,
                                  const std::string& newId);
    bool beatdataSetPresetLocked(const std::string& id, bool value);
    bool beatdataSetPresetFavorite(const std::string& id,
                                   bool value);
    bool beatdataSetPresetNote(const std::string& id,
                               const std::string& note);
    bool beatdataMovePreset(const std::string& id, int newIndex);
    bool beatdataRenamePreset(const std::string& id,
                              const std::string& newName);
    bool beatdataDuplicatePreset(const std::string& id,
                                 const std::string& newId);
    bool beatdataAddPresetFromGrid(const std::string& presetId,
                                   const std::string& name,
                                   const std::string& profileId,
                                   const std::string& gridId);
    // op: delete|add-tag|remove-tag|prefix-title|favorite|lock|
    // shift-offset-ms (locked-safe core batch; offset shift is
    // catalog data only, nothing is played or analysed).
    bool beatdataBatch(const std::vector<std::string>& ids,
                       const std::string& op,
                       const std::string& valueText, int valueInt);
    bool beatdataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core LUMEN_BEATDATA/1 single-profile codec import (adds/
    // updates one stored profile; Teach/saved searches kept).
    bool beatdataImportProfile(const std::string& encoded);
    // Core LUMEN_BEATDATA/2 catalog codec (Catalog only; Teach/
    // saved searches kept on import, imported ones do not
    // exist). importData replaces the catalog; policy 0
    // reject|1 skip|2 replace-unlocked|3 rename-incoming
    // merges atomically.
    bool beatdataImportData(const std::string& encoded);
    bool beatdataImportPolicy(const std::string& encoded,
                              int policy);
    [[nodiscard]] std::string beatdataExportData() const;
    bool beatdataSetProfileName(const std::string& name);
    bool beatdataRequestOutput(bool enabled);
    [[nodiscard]] const BeatdataProfile& beatdataProfile() const {
        return beatdataProfile_;
    }
    [[nodiscard]] const beatdata::Catalog& beatdataLive() const {
        return beatdataLive_;
    }
    // Search view (core Filter semantics). View only: not
    // undoable, not persisted. min/maxMs -1 = unbounded;
    // min/maxBpm -1 = unbounded; sortIdx 0 id|1 title|2 artist|
    // 3 duration|4 bpm|5 registry|6 favorite.
    bool beatdataSearch(const std::string& text,
                        const std::string& tag,
                        std::int64_t minMs, std::int64_t maxMs,
                        double minBpm, double maxBpm,
                        int sortIdx, bool descending,
                        const std::vector<std::string>& tagsAny,
                        bool favoritesOnly, bool lockedOnly);
    bool beatdataSaveSearch(const std::string& name);
    bool beatdataApplySavedSearch(const std::string& name);
    bool beatdataDeleteSavedSearch(const std::string& name);
    // AI profile hooks (transient proposal; apply is a
    // validated profile-domain commit only: no audio analysed/
    // played, never applied to the live catalog automatically).
    // teach mode 0 accept|1 reject|2 edit; reject records the
    // proposal signature (persisted).
    bool beatdataPropose(const std::string& purpose,
                         const std::vector<std::string>& tags,
                         bool favorite);
    bool beatdataPreviewProposal(const std::string& profileId);
    bool beatdataApplyProposal(const std::string& profileId);
    bool beatdataTeachFeedback(int mode);
    // Profile->live session (explicit transfer to the declared
    // inert beat-library layer; programmer/cue/playback/output
    // untouched, no audio device/file read).
    bool beatdataCapture();
    bool beatdataPreview();
    bool beatdataClearPreview();
    bool beatdataApply();  // atomic, stale/locked-guarded
    bool beatdataDiscard();
    bool beatdataSessionUndo();
    bool beatdataSessionRedo();
    bool beatdataUndo();  // profile domain
    bool beatdataRedo();
    [[nodiscard]] bool beatdataCaptured() const {
        return beatdataCaptured_;
    }
    [[nodiscard]] BeatdataState beatdataState() const;
    [[nodiscard]] std::string beatdataStateJson() const;

    // ---- cmddata profile + inert command-library layer ----
    // Library edits are atomic candidate commits (see
    // CmddataState for caps); identical edits are no-op
    // successes. setCommand/setMacro/setPreset/setTemplate
    // mirror the S10.91 core C API editors (metadata edit
    // preserves tags/note/locked/favorite; locked entries
    // refuse edit; referenced command/macro removal refused).
    // Lines are text only: expand/render are preview only,
    // nothing is executed, credential-like text is refused.
    // requestOutput(true) is always refused (TX OFF).
    // kindIdx: 0 command|1 macro|2 preset|3 template.
    bool cmddataSetCommand(const std::string& name,
                           const std::string& description);
    bool cmddataRemoveCommand(const std::string& name);
    bool cmddataSetMacro(const std::string& name,
                         const std::string& description,
                         const std::vector<std::string>& lines);
    bool cmddataRemoveMacro(const std::string& name);
    bool cmddataSetPreset(const std::string& name,
                          const std::string& description,
                          const std::vector<std::string>& lines);
    bool cmddataRemovePreset(const std::string& name);
    bool cmddataExpandPreset(const std::string& name);
    bool cmddataSetTemplate(const std::string& name,
                            const std::string& description,
                            const std::string& body);
    bool cmddataRemoveTemplate(const std::string& name);
    bool cmddataExpandScript(const std::string& script);
    bool cmddataRenderTemplate(const std::string& name,
                               const std::string& valuesCsv);
    bool cmddataSetLocked(int kindIdx, const std::string& name,
                          bool value);
    bool cmddataSetFavorite(int kindIdx, const std::string& name,
                            bool value);
    bool cmddataSetNote(int kindIdx, const std::string& name,
                        const std::string& note);
    bool cmddataSetTags(int kindIdx, const std::string& name,
                        const std::vector<std::string>& tags);
    bool cmddataMoveEntry(int kindIdx, const std::string& name,
                          int newIndex);
    bool cmddataRenameEntry(int kindIdx, const std::string& name,
                            const std::string& newName);
    bool cmddataDuplicateEntry(int kindIdx,
                               const std::string& name,
                               const std::string& newName);
    bool cmddataAddPresetFromMacro(const std::string& name,
                                   const std::string& macroName);
    bool cmddataAddTemplateFromPreset(
        const std::string& name, const std::string& presetName);
    bool cmddataBatch(const std::vector<std::string>& ids,
                      const std::string& op,
                      const std::string& valueText, int valueInt);
    bool cmddataReport(int format);  // 0 text|1 CSV|2 Markdown
    // Core catalog codec import (library only; Teach/saved
    // searches kept unless x-teach/x-search snapshot records
    // are present, then they replace atomically).
    bool cmddataImportProfile(const std::string& encoded);
    bool cmddataImportData(const std::string& encoded);
    bool cmddataImportPolicy(const std::string& encoded,
                             int policy);
    [[nodiscard]] std::string cmddataExportData() const;
    // Sets the library (core profile) name, valid-name rules.
    bool cmddataSetProfileName(const std::string& name);
    bool cmddataRequestOutput(bool enabled);
    [[nodiscard]] const CmddataProfile& cmddataProfile() const {
        return cmddataProfile_;
    }
    [[nodiscard]] const cmddata::Profile& cmddataLive() const {
        return cmddataLive_;
    }
    // Search view (core SearchQuery semantics). View only:
    // not undoable, not persisted. kindIdx -1 = any;
    // sortIdx 0 name asc|1 name desc|2 kind+name|3 registry|
    // 4 favorite.
    bool cmddataSearch(const std::string& text, int kindIdx,
                       int sortIdx,
                       const std::vector<std::string>& tagsAny,
                       bool favoritesOnly, bool lockedOnly);
    bool cmddataSaveSearch(const std::string& name);
    bool cmddataApplySavedSearch(const std::string& name);
    bool cmddataDeleteSavedSearch(const std::string& name);
    // AI macro hooks (transient proposal; apply is a validated
    // profile-domain commit only: lines never executed, never
    // applied to the live library automatically). teach mode
    // 0 accept|1 reject|2 edit; reject records the proposal
    // signature (persisted).
    bool cmddataPropose(const std::string& purpose,
                        const std::vector<std::string>& tags,
                        bool favorite);
    bool cmddataPreviewProposal(const std::string& name);
    bool cmddataApplyProposal(const std::string& name);
    bool cmddataTeachFeedback(int mode);
    // Profile->live session (explicit transfer to the declared
    // inert command-library layer; programmer/cue/playback/
    // output untouched, no line executed).
    bool cmddataCapture();
    bool cmddataPreview();
    bool cmddataClearPreview();
    bool cmddataApply();  // atomic, stale/locked-guarded
    bool cmddataDiscard();
    bool cmddataSessionUndo();
    bool cmddataSessionRedo();
    bool cmddataUndo();  // profile domain
    bool cmddataRedo();
    [[nodiscard]] bool cmddataCaptured() const {
        return cmddataCaptured_;
    }
    [[nodiscard]] CmddataState cmddataState() const;
    [[nodiscard]] std::string cmddataStateJson() const;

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

    // ---- executor playback (virtual output layer, pri 15) ----
    playback2::Status storeExecutorCue(
        int sequenceId, double cueNumber, std::string name,
        const std::vector<ExecutorOutput::AttrValue>& values, double fadeIn);
    playback2::Status storeExecutorCue(
        int sequenceId, double cueNumber, std::string name,
        const std::vector<ExecutorOutput::AttrValue>& values,
        playback2::CueTiming timing);
    playback2::Status assignExecutor(int page, int slot, int sequenceId,
                                     std::string name, int priority);
    playback2::Status assignExecutorConfig(playback2::ExecutorConfig config);
    playback2::Status unassignExecutor(int page, int slot);
    playback2::Status moveExecutor(playback2::ExecId from, playback2::ExecId to,
                                   bool overwrite = false);
    playback2::Status swapExecutors(playback2::ExecId a, playback2::ExecId b);
    playback2::Status addExecutorPage(playback2::Page page);
    playback2::Status removeExecutorPage(int page);
    playback2::Status copyExecutorPage(int fromPage, int toPage,
                                       bool overwrite = false);
    playback2::Status setExecutorPage(
        int page, playback2::PageChangeMode mode =
                     playback2::PageChangeMode::KeepActive);
    playback2::Status nextExecutorPage(
        playback2::PageChangeMode mode =
            playback2::PageChangeMode::KeepActive);
    playback2::Status prevExecutorPage(
        playback2::PageChangeMode mode =
            playback2::PageChangeMode::KeepActive);
    [[nodiscard]] int currentExecutorPage() const;

    playback2::Status executorGo(int page, int slot);
    playback2::Status executorGo(int page, int slot, double fadeOverride);
    playback2::Status executorGoBack(int page, int slot,
                                     double fadeOverride = -1);
    playback2::Status executorGotoCue(int page, int slot, double cueNumber,
                                      double fadeOverride = -1);
    playback2::Status executorAssertCue(int page, int slot);
    playback2::Status executorRelease(int page, int slot);
    playback2::Status executorRelease(int page, int slot,
                                      playback2::ReleaseMode mode,
                                      double fade = -1);
    int executorReleaseAll(const playback2::ReleaseAllOptions& options = {});
    playback2::Status executorPause(int page, int slot, bool paused = true);
    playback2::Status executorButton(int page, int slot, bool pressed);
    playback2::Status executorSetFlash(int page, int slot, bool on);
    playback2::Status executorSetSwap(int page, int slot, bool on);
    playback2::Status executorSetTemp(int page, int slot, bool on);
    playback2::Status executorSetFader(int page, int slot, double value);
    playback2::Status executorSetFaderPhysical(int page, int slot, double value);
    playback2::Status executorKillOthers(int page, int slot);

    playback2::Status executorSetChaseRunning(int page, int slot, bool running);
    playback2::Status executorChaseStep(int page, int slot);
    playback2::Status executorTap(int page, int slot);
    playback2::Status executorSetChaseBpm(int page, int slot, double bpm);
    void executorTapGlobal();
    [[nodiscard]] double executorGlobalBpm() const;
    void executorSyncBeat(double bpm);
    void executorSetGlobalRate(double rate);
    [[nodiscard]] double executorGlobalRate() const;

    playback2::Status removeExecutorSequence(int sequenceId);
    playback2::Status removeExecutorCue(int sequenceId, double cueNumber);
    [[nodiscard]] std::size_t executorCount() const;
    [[nodiscard]] std::size_t activeExecutorCount() const;
    [[nodiscard]] std::vector<playback2::ExecutorView> executorViews() const;
    [[nodiscard]] std::optional<playback2::ExecutorView> executorView(
        int page, int slot) const;
    [[nodiscard]] std::string executorExplain(
        int fixtureId, const std::string& attribute) const;
    [[nodiscard]] const ExecutorOutput& executorOutput() const;

    playback2::Status setGroupMaster(int groupId, double value);
    playback2::Status setGroupPositionMaster(int groupId, double value);
    [[nodiscard]] double groupMaster(int groupId) const;
    [[nodiscard]] double groupPositionMaster(int groupId) const;

    playback2::Status importProjectSequence(int sequenceId, int page, int slot,
                                            int priority);
    playback2::Status importProjectExecutors();

    // ---- executor persistence (show file) ----
    // Full executor-layer state incl. park + fx-snapshot entries
    // (identity-based):
    // pages/current page, sequences/cues,
    // executor configs, faders, on-state/current cue, chase, global
    // rate, group masters and grand master. Blackout is NEVER saved or
    // restored (a loaded show always starts un-blacked-out); flash/swap
    // holds are momentary and not saved. Values whose fixture/attribute
    // no longer exists are dropped and counted (see
    // executorStateLastDropped()). Deserialize is atomic on error.
    [[nodiscard]] std::string executorStateSerialize() const;
    playback2::Status executorStateDeserialize(const std::string& text);
    [[nodiscard]] int executorStateLastDropped() const {
        return executorStateLastDropped_;
    }
    // Capture live executor state into project().executorState, then
    // atomic-save the whole .lumen show. loadShowFile replaces the
    // project and restores the executor layer from it (loadProject does
    // the same restore whenever the project carries executor state).
    playback2::Status saveShowFile(const std::string& path);
    playback2::Status loadShowFile(const std::string& path);
    // Non-empty when the last loadProject carried executor state that
    // failed to restore (executor layer then starts empty, show loads).
    [[nodiscard]] const std::string& executorRestoreError() const {
        return executorRestoreError_;
    }

    // ---- effects / phasers ----
    bool addEffect(core::EffectInstance effect);
    // Replace the effect with the same id in place (stack order kept,
    // so LTP precedence vs other effects does not change). False if
    // the id is unknown or no fixture has the attribute.
    bool updateEffect(core::EffectInstance effect);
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
    // Real show groups (patch) + console presets, for search/index UIs
    // (command palette). Read-only listings; no output path (TX OFF).
    [[nodiscard]] std::string groupListJson() const;
    [[nodiscard]] std::string presetListJson() const;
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
    void resolveHighlightRoles();  // flat per-fixture focus flags
    void resolveSneakFlat();       // identity entries -> flat slot arrays
    [[nodiscard]] double sneakElapsed() const;
    [[nodiscard]] double sneakSample(const SneakEntry& e,
                                     double elapsed) const;
    struct BlindSnapshot;  // undo record (defined with the state below)
    void pushBlindUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreBlindSnapshot(const BlindSnapshot& snap);
    void refreshBlindFlat();  // session -> flat SlotValue arrays
    [[nodiscard]] BlindEntry blindEntryComputed(
        const BlindEntry& stored) const;
    struct AlignFanSnapshot;  // undo record (defined with state below)
    void pushAlignFanUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreAlignFanSnapshot(const AlignFanSnapshot& snap);
    void refreshAlignFanFlat();
    [[nodiscard]] AlignFanEntry alignFanEntryComputed(
        const AlignFanEntry& stored) const;
    struct HomeSnapshot;
    void pushHomeUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreHomeSnapshot(const HomeSnapshot& snap);
    void refreshHomeFlat();
    [[nodiscard]] HomeEntry homeEntryComputed(
        const HomeEntry& stored) const;
    // Build preview rows for selection/scope from live; false (out
    // untouched) when rows would exceed the 8192 cap.
    [[nodiscard]] bool buildHomeEntries(
        const std::vector<int>& selection, const std::string& scope,
        std::vector<HomeEntry>& out) const;
    struct CloneSnapshot;
    void pushCloneUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreCloneSnapshot(const CloneSnapshot& snap);
    void refreshCloneFlat();
    [[nodiscard]] CloneEntry cloneEntryComputed(
        const CloneEntry& stored) const;
    [[nodiscard]] bool buildCloneEntries(
        int source, const std::vector<int>& targets,
        const std::string& scope, const std::string& mode,
        std::vector<CloneEntry>& out) const;
    // Programmer mutated outside home/clone: refresh flat stale
    // state + bump domains for captured sessions.
    void noteProgrammerChangedSessions();
    struct ProgdataSnapshot;
    void pushProgdataSessionUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreProgdataSnapshot(const ProgdataSnapshot& snap);
    void refreshProgdataFlat();
    [[nodiscard]] ProgdataEntry progdataEntryComputed(
        const ProgdataEntry& stored) const;
    [[nodiscard]] bool buildProgdataEntries(
        std::vector<ProgdataEntry>& out) const;
    // Atomic profile commit: canonicalize/validate candidate, then
    // swap (identical = no-op). Invalidates an open preview.
    bool commitProgdataProfile(progdata::Profile candidate);
    void clearProgdataSession();
    struct AttrdataSnapshot;
    void pushAttrdataSessionUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restoreAttrdataSnapshot(const AttrdataSnapshot& snap);
    void refreshAttrdataFlat();
    [[nodiscard]] AttrdataEntry attrdataEntryComputed(
        const AttrdataEntry& stored) const;
    [[nodiscard]] bool buildAttrdataEntries(
        const std::vector<int>& selection,
        std::vector<AttrdataEntry>& out) const;
    bool commitAttrdataProfile(AttrdataProfile candidate);
    void clearAttrdataSession();
    struct PaldataSnapshot;
    void pushPaldataSessionUndo(
        const std::vector<std::pair<int, std::string>>& progAffected = {},
        const std::vector<std::pair<std::pair<int, std::string>,
                                    std::optional<double>>>& progGuard = {});
    void restorePaldataSnapshot(const PaldataSnapshot& snap);
    void refreshPaldataFlat();
    [[nodiscard]] PaldataEntry paldataEntryComputed(
        const PaldataEntry& stored) const;
    [[nodiscard]] bool buildPaldataEntries(
        const std::vector<int>& selection, const std::string& paletteId,
        double offset, double spread, bool reverse,
        std::vector<PaldataEntry>& out) const;
    bool commitPaldataProfile(PaldataProfile candidate);
    void clearPaldataSession();
    struct MacrodataSnapshot;
    void pushMacrodataSessionUndo();
    void restoreMacrodataSnapshot(const MacrodataSnapshot& snap);
    [[nodiscard]] MacrodataEntry macrodataEntryComputed(
        const MacrodataEntry& stored) const;
    [[nodiscard]] std::vector<MacrodataEntry>
    buildMacrodataEntries() const;
    bool commitMacrodataProfile(MacrodataProfile candidate);
    void clearMacrodataSession();
    // Persistence/copy/load hooks (macrodata_engine.cpp).
    [[nodiscard]] std::string macrodataSnapshotEncode() const;
    bool macrodataSnapshotDecode(const std::string& text,
                                 MacrodataProfile& profile,
                                 std::vector<macrodata::Macro>& live) const;
    void macrodataResetState();
    void macrodataCopyStateFrom(const ShowEngine& other);
    void macrodataRestoreState(MacrodataProfile profile,
                               std::vector<macrodata::Macro> live);
    struct TeachdataSnapshot;
    void pushTeachdataSessionUndo();
    void restoreTeachdataSnapshot(const TeachdataSnapshot& snap);
    [[nodiscard]] TeachdataEntry teachdataEntryComputed(
        const TeachdataEntry& stored) const;
    [[nodiscard]] std::vector<TeachdataEntry>
    buildTeachdataEntries() const;
    bool commitTeachdataProfile(TeachdataProfile candidate);
    void clearTeachdataSession();
    void refreshTeachdataPreview();
    // Persistence/copy/load hooks (teachdata_engine.cpp).
    [[nodiscard]] std::string teachdataSnapshotEncode() const;
    bool teachdataSnapshotDecode(
        const std::string& text, TeachdataProfile& profile,
        std::vector<teachdata::Example>& live) const;
    void teachdataResetState();
    void teachdataCopyStateFrom(const ShowEngine& other);
    void teachdataRestoreState(
        TeachdataProfile profile,
        std::vector<teachdata::Example> live);
    struct UserdataSnapshot;
    void pushUserdataSessionUndo();
    void restoreUserdataSnapshot(const UserdataSnapshot& snap);
    [[nodiscard]] UserdataEntry userdataEntryComputed(
        const UserdataEntry& stored) const;
    [[nodiscard]] std::vector<UserdataEntry>
    buildUserdataEntries() const;
    bool commitUserdataProfile(UserdataProfile candidate);
    void clearUserdataSession();
    // Persistence/copy/load hooks (userdata_engine.cpp).
    [[nodiscard]] std::string userdataSnapshotEncode() const;
    bool userdataSnapshotDecode(
        const std::string& text, UserdataProfile& profile,
        userdata::Store& live) const;
    void userdataResetState();
    void userdataCopyStateFrom(const ShowEngine& other);
    void userdataRestoreState(UserdataProfile profile,
                              userdata::Store live);
    struct TcdataSnapshot;
    void pushTcdataSessionUndo();
    void restoreTcdataSnapshot(const TcdataSnapshot& snap);
    [[nodiscard]] TcdataEntry tcdataEntryComputed(
        const TcdataEntry& stored) const;
    [[nodiscard]] std::vector<TcdataEntry>
    buildTcdataEntries() const;
    bool commitTcdataProfile(TcdataProfile candidate);
    void clearTcdataSession();
    // Persistence/copy/load hooks (tcdata_engine.cpp).
    [[nodiscard]] std::string tcdataSnapshotEncode() const;
    bool tcdataSnapshotDecode(const std::string& text,
                              TcdataProfile& profile,
                              tcdata::CueRegistry& live) const;
    void tcdataResetState();
    void tcdataCopyStateFrom(const ShowEngine& other);
    void tcdataRestoreState(TcdataProfile profile,
                            tcdata::CueRegistry live);
    struct BeatdataSnapshot;
    void pushBeatdataSessionUndo();
    void restoreBeatdataSnapshot(const BeatdataSnapshot& snap);
    [[nodiscard]] BeatdataEntry beatdataEntryComputed(
        const BeatdataEntry& stored) const;
    [[nodiscard]] std::vector<BeatdataEntry>
    buildBeatdataEntries() const;
    bool commitBeatdataProfile(BeatdataProfile candidate);
    void clearBeatdataSession();
    // Persistence/copy/load hooks (beatdata_engine.cpp).
    [[nodiscard]] std::string beatdataSnapshotEncode() const;
    bool beatdataSnapshotDecode(const std::string& text,
                                BeatdataProfile& profile,
                                beatdata::Catalog& live) const;
    void beatdataResetState();
    void beatdataCopyStateFrom(const ShowEngine& other);
    void beatdataRestoreState(BeatdataProfile profile,
                              beatdata::Catalog live);
    struct CmddataSnapshot;
    void pushCmddataSessionUndo();
    void restoreCmddataSnapshot(const CmddataSnapshot& snap);
    [[nodiscard]] CmddataEntry cmddataEntryComputed(
        const CmddataEntry& stored) const;
    [[nodiscard]] std::vector<CmddataEntry>
    buildCmddataEntries() const;
    bool commitCmddataProfile(CmddataProfile candidate);
    void clearCmddataSession();
    // Persistence/copy/load hooks (cmddata_engine.cpp).
    [[nodiscard]] std::string cmddataSnapshotEncode() const;
    bool cmddataSnapshotDecode(const std::string& text,
                               CmddataProfile& profile,
                               cmddata::Profile& live) const;
    void cmddataResetState();
    void cmddataCopyStateFrom(const ShowEngine& other);
    void cmddataRestoreState(CmddataProfile profile,
                             cmddata::Profile live);
    struct SneakSnapshot;  // undo record (defined with the state below)
    void pushSneakUndo(
        const std::vector<std::pair<int, std::string>>& affected);
    void restoreSneakSnapshot(const SneakSnapshot& snap);
    // Programmer write by identity (model + flat slot when patched):
    // undo/cancel must not lose values for currently unpatched
    // fixtures; re-patching reactivates them via rebuild.
    void setProgrammerIdentity(int fixtureId, const std::string& attribute,
                               std::optional<double> value);
    void registerAiHooks();
    void rebuildEffectsFromShadow();
    void syncExecutorLayer();
    playback2::Status executorStatus(playback2::Status status);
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
    ExecutorOutput executorOutput_;

    // Control state.
    double time_ = 0.0;
    std::uint64_t frame_ = 0;
    double grandMaster_ = 1.0;
    bool blackout_ = false;
    int executorStateLastDropped_ = 0;
    std::string executorRestoreError_;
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
    // Park registry (identity) + flat per-slot resolution for renderFrame.
    std::map<std::pair<int, std::string>, ParkEntry> parkEntries_;
    std::vector<double> parkValues_;
    std::vector<char> parkPresent_;
    // Highlight identity state + flat resolution for renderFrame
    // (allocation-free: roles precomputed, values written per frame).
    enum class HighlightMode { Off, Highlight, Solo };
    HighlightMode highlightMode_ = HighlightMode::Off;
    std::vector<int> highlightSelection_;
    int highlightStep_ = -1;
    double highlightLevel_ = 1.0, highlightOthers_ = 0.15;
    std::vector<char> highlightFocusByFixture_;  // per fixtureInfos_ index
    std::vector<double> highlightValues_;
    std::vector<char> highlightPresent_;
    std::vector<char> highlightRole_;
    // Fx-snapshot registry (identity) + flat per-slot resolution.
    std::map<std::pair<int, std::string>, FxSnapshotEntry> fxSnapshotEntries_;
    std::string fxSnapshotSource_;
    double fxSnapshotPhase_ = 0.0;
    std::vector<double> fxSnapshotValues_;
    std::vector<char> fxSnapshotPresent_;
    // Sneak identity record + flat per-slot resolution for renderFrame
    // (allocation-free sampling: from/base/delay precomputed per slot).
    // belowProgrammerValues_ is the merged pri<=35 value per slot at
    // last render: the base a sneak start captures.
    enum class SneakPhase { Idle, Running, Completed, Cancelled };
    SneakPhase sneakPhase_ = SneakPhase::Idle;
    std::vector<int> sneakTargets_;
    std::string sneakScope_ = "all", sneakCurve_ = "smooth";
    double sneakDuration_ = 0.0, sneakStagger_ = 0.0;
    double sneakStartTime_ = 0.0, sneakFrozenElapsed_ = 0.0;
    std::vector<SneakEntry> sneakEntries_;
    std::vector<double> sneakFromValues_, sneakBaseValues_, sneakDelays_;
    std::vector<char> sneakPresent_;
    std::vector<double> belowProgrammerValues_;
    struct SneakSnapshot {
        SneakPhase phase = SneakPhase::Idle;
        std::vector<int> targets;
        std::string scope = "all", curve = "smooth";
        double duration = 0.0, stagger = 0.0, elapsed = 0.0;
        std::vector<SneakEntry> entries;
        // Programmer state for the affected identities only.
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmer;
    };
    std::vector<SneakSnapshot> sneakUndo_, sneakRedo_;
    // Blind session (identity map; no flat output layer -- the flat
    // arrays below only feed SlotValue/diagnostics reads).
    bool blindCaptured_ = false;
    std::string blindStrategy_ = "per-attribute";
    std::map<std::pair<int, std::string>, BlindEntry> blindEntries_;
    std::map<std::pair<int, std::string>, std::string> blindResolutions_;
    struct BlindSnapshot {
        bool captured = false;
        std::string strategy = "per-attribute";
        std::map<std::pair<int, std::string>, BlindEntry> entries;
        std::map<std::pair<int, std::string>, std::string> resolutions;
        // Programmer state to restore (apply undo only) + the state
        // the programmer must still be in for the restore to be safe.
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<BlindSnapshot> blindUndo_, blindRedo_;
    std::vector<char> blindFlatPresent_, blindFlatValuePresent_;
    std::vector<double> blindFlatValues_;
    std::vector<char> blindFlatBasePresent_;
    std::vector<double> blindFlatBaseValues_;
    std::vector<char> blindFlatConflict_, blindFlatMergedPresent_;
    std::vector<double> blindFlatMergedValues_;
    // Align/fan session (ordered identity rows; no output layer --
    // flat arrays only feed SlotValue/diagnostics reads).
    bool alignFanCaptured_ = false;
    std::string alignFanAttribute_, alignFanOp_;
    double alignFanOpA_ = 0.0, alignFanOpB_ = 0.0;
    std::uint32_t alignFanOpSeed_ = 0;
    std::vector<AlignFanEntry> alignFanEntries_;
    struct AlignFanSnapshot {
        bool captured = false;
        std::string attribute, op;
        double opA = 0.0, opB = 0.0;
        std::uint32_t opSeed = 0;
        std::vector<AlignFanEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<AlignFanSnapshot> alignFanUndo_, alignFanRedo_;
    std::vector<char> alignFanFlatPresent_, alignFanFlatBasePresent_;
    std::vector<double> alignFanFlatBaseValues_;
    std::vector<char> alignFanFlatPreviewPresent_;
    std::vector<double> alignFanFlatPreviewValues_;
    std::vector<char> alignFanFlatChanged_, alignFanFlatClamped_;
    std::vector<char> alignFanFlatStale_, alignFanFlatPhasePresent_;
    std::vector<double> alignFanFlatPhaseValues_;
    std::vector<int> alignFanFlatIndex_;
    // Home registry (persisted) + session (not persisted; flat
    // arrays only feed SlotValue/diagnostics reads).
    std::map<std::string, double> homeDefaults_;
    bool homeCaptured_ = false, homeHasPreview_ = false;
    std::vector<int> homeSelection_;
    std::string homeScope_ = "all";
    std::vector<HomeEntry> homeEntries_;
    struct HomeSnapshot {
        std::map<std::string, double> defaults;
        bool captured = false, hasPreview = false;
        std::vector<int> selection;
        std::string scope = "all";
        std::vector<HomeEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<HomeSnapshot> homeUndo_, homeRedo_;
    std::vector<char> homeFlatPresent_, homeFlatBasePresent_;
    std::vector<double> homeFlatBaseValues_;
    std::vector<char> homeFlatPreviewPresent_;
    std::vector<double> homeFlatPreviewValues_;
    std::vector<char> homeFlatChanged_, homeFlatStale_;
    std::vector<int> homeFlatIndex_, homeFlatRole_;
    // Clone session (not persisted; flat arrays as above).
    bool cloneCaptured_ = false, cloneHasPreview_ = false;
    int cloneSource_ = 0;
    std::vector<int> cloneTargets_;
    std::string cloneScope_ = "all", cloneMode_ = "copy";
    std::vector<CloneEntry> cloneEntries_;
    struct CloneSnapshot {
        bool captured = false, hasPreview = false;
        int source = 0;
        std::vector<int> targets;
        std::string scope = "all", mode = "copy";
        std::vector<CloneEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<CloneSnapshot> cloneUndo_, cloneRedo_;
    std::vector<char> cloneFlatPresent_, cloneFlatBasePresent_;
    std::vector<double> cloneFlatBaseValues_;
    std::vector<char> cloneFlatSourceBasePresent_;
    std::vector<double> cloneFlatSourceBaseValues_;
    std::vector<char> cloneFlatPreviewPresent_;
    std::vector<double> cloneFlatPreviewValues_;
    std::vector<char> cloneFlatChanged_, cloneFlatStale_;
    std::vector<int> cloneFlatIndex_, cloneFlatRole_;
    // Progdata profile (persisted) + stored->live session (not
    // persisted; flat arrays only feed SlotValue/diagnostics).
    progdata::Profile progdataProfile_;
    std::string progdataGroupQuery_, progdataSelectionQuery_;
    int progdataGroupFixture_ = -1, progdataSelectionFixture_ = -1;
    int progdataGroupMin_ = -1, progdataSelectionMin_ = -1;
    int progdataGroupMax_ = -1, progdataSelectionMax_ = -1;
    int progdataGroupSort_ = 1, progdataSelectionSort_ = 1;
    bool progdataGroupDesc_ = false, progdataSelectionDesc_ = false;
    bool progdataCaptured_ = false, progdataHasPreview_ = false;
    std::vector<ProgdataEntry> progdataEntries_;
    std::vector<progdata::Profile> progdataUndo_, progdataRedo_;
    struct ProgdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<ProgdataEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<ProgdataSnapshot> progdataSessionUndo_,
        progdataSessionRedo_;
    std::vector<char> progdataFlatPresent_, progdataFlatBasePresent_;
    std::vector<double> progdataFlatBaseValues_;
    std::vector<char> progdataFlatPreviewPresent_;
    std::vector<double> progdataFlatPreviewValues_;
    std::vector<char> progdataFlatChanged_, progdataFlatStale_;
    std::vector<int> progdataFlatIndex_, progdataFlatRole_;
    std::vector<int> progdataFlatStored_;
    // Attrdata profile (persisted) + stored->live session (not
    // persisted; flat arrays only feed SlotValue/diagnostics).
    AttrdataProfile attrdataProfile_;
    std::string attrdataAttrQuery_, attrdataColorQuery_,
        attrdataPresetQuery_;
    int attrdataKindIdx_ = -1, attrdataSortIdx_ = 1;
    bool attrdataAttrDesc_ = false, attrdataColorDesc_ = false,
         attrdataPresetDesc_ = false;
    bool attrdataCaptured_ = false, attrdataHasPreview_ = false;
    std::vector<int> attrdataSelection_;
    std::vector<AttrdataEntry> attrdataEntries_;
    std::vector<AttrdataProfile> attrdataUndo_, attrdataRedo_;
    struct AttrdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<int> selection;
        std::vector<AttrdataEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<AttrdataSnapshot> attrdataSessionUndo_,
        attrdataSessionRedo_;
    std::vector<char> attrdataFlatPresent_, attrdataFlatBasePresent_;
    std::vector<double> attrdataFlatBaseValues_;
    std::vector<char> attrdataFlatPreviewPresent_;
    std::vector<double> attrdataFlatPreviewValues_;
    std::vector<char> attrdataFlatChanged_, attrdataFlatStale_;
    std::vector<int> attrdataFlatIndex_, attrdataFlatRole_;
    // Paldata profile (persisted) + palette->live session (not
    // persisted; flat arrays only feed SlotValue/diagnostics).
    PaldataProfile paldataProfile_;
    paldata::Filter paldataFilter_{"", {}, paldata::SortBy::Name, false};
    paldata::BatchResult paldataBatch_;
    paldata::ImportResult paldataImportResult_;
    paldata::PaletteProposal paldataProposal_;
    std::string paldataPreviewText_, paldataReportText_;
    bool paldataCaptured_ = false, paldataHasPreview_ = false;
    std::vector<int> paldataSelection_;
    std::string paldataPaletteId_;
    double paldataOffset_ = 0.0, paldataSpread_ = 1.0;
    bool paldataReverse_ = false;
    std::vector<PaldataEntry> paldataEntries_;
    std::vector<PaldataProfile> paldataUndo_, paldataRedo_;
    struct PaldataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<int> selection;
        std::string paletteId;
        double offset = 0.0, spread = 1.0;
        bool reverse = false;
        std::vector<PaldataEntry> entries;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerRestore;
        std::vector<std::pair<std::pair<int, std::string>,
                              std::optional<double>>> programmerGuard;
    };
    std::vector<PaldataSnapshot> paldataSessionUndo_,
        paldataSessionRedo_;
    std::vector<char> paldataFlatPresent_, paldataFlatBasePresent_;
    std::vector<double> paldataFlatBaseValues_, paldataFlatPositions_;
    std::vector<char> paldataFlatPreviewPresent_;
    std::vector<double> paldataFlatPreviewValues_;
    std::vector<char> paldataFlatChanged_, paldataFlatStale_;
    std::vector<int> paldataFlatIndex_, paldataFlatRole_;
    // Macrodata profile + live library (persisted) + session (not
    // persisted). Live layer is inert data, never rendered/executed.
    MacrodataProfile macrodataProfile_;
    std::vector<macrodata::Macro> macrodataLive_;
    macrodata::Query macrodataQuery_{};
    macrodata::BatchResult macrodataBatch_;
    macrodata::ImportResult macrodataImportResult_;
    macrodata::MacroProposal macrodataProposal_;
    std::string macrodataPreviewText_, macrodataReportText_;
    bool macrodataCaptured_ = false, macrodataHasPreview_ = false;
    std::vector<MacrodataEntry> macrodataEntries_;
    std::vector<MacrodataProfile> macrodataUndo_, macrodataRedo_;
    struct MacrodataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<MacrodataEntry> entries;
        std::vector<macrodata::Macro> liveRestore;
        std::vector<macrodata::Macro> liveGuard;
        bool guardLive = false;
    };
    std::vector<MacrodataSnapshot> macrodataSessionUndo_,
        macrodataSessionRedo_;
    // Teachdata profile + live library (persisted) + session
    // (not persisted). Live layer is inert data, never rendered,
    // no intent/inference executed.
    TeachdataProfile teachdataProfile_;
    std::vector<teachdata::Example> teachdataLive_;
    teachdata::Filter teachdataFilter_{};
    teachdata::BatchResult teachdataBatch_{};
    std::string teachdataBatchOp_;
    bool teachdataBatchSet_ = false;
    teachdata::ImportResult teachdataImportResult_{};
    bool teachdataImportSet_ = false;
    teachdata::Intent teachdataIntent_{};
    bool teachdataPreviewSet_ = false;
    bool teachdataPreviewBySituation_ = false;
    std::string teachdataPreviewId_;
    teachdata::Situation teachdataPreviewSituation_ =
        teachdata::Situation::Chorus;
    int teachdataPreviewMinRating_ = 0;
    std::string teachdataReportText_;
    int teachdataReportFormat_ = 0;
    bool teachdataCaptured_ = false, teachdataHasPreview_ = false;
    std::vector<TeachdataEntry> teachdataEntries_;
    std::vector<TeachdataProfile> teachdataUndo_, teachdataRedo_;
    struct TeachdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<TeachdataEntry> entries;
        std::vector<teachdata::Example> liveRestore;
        std::vector<teachdata::Example> liveGuard;
        bool guardLive = false;
    };
    std::vector<TeachdataSnapshot> teachdataSessionUndo_,
        teachdataSessionRedo_;
    // Userdata profile + live library (persisted) + session
    // (not persisted). Live layer is inert data, never rendered,
    // no login/auth, no current operator/locale/theme set.
    UserdataProfile userdataProfile_;
    userdata::Store userdataLive_;
    userdata::ProfileFilter userdataFilter_{};
    int userdataSortIdx_ = 3;
    bool userdataDescending_ = false;
    userdata::BatchResult userdataBatch_{};
    std::string userdataBatchOp_;
    bool userdataBatchSet_ = false;
    userdata::ImportResult userdataImportResult_{};
    bool userdataImportSet_ = false;
    userdata::ProfileProposal userdataProposal_{};
    std::string userdataPreviewText_;
    bool userdataCodecPreviewValid_ = false;
    std::string userdataCodecPreviewId_;
    std::size_t userdataCodecPreviewBytes_ = 0;
    bool userdataCodecPreviewDecodedOk_ = false;
    std::string userdataReportText_;
    int userdataReportFormat_ = 0;
    bool userdataCaptured_ = false, userdataHasPreview_ = false;
    std::vector<UserdataEntry> userdataEntries_;
    std::vector<UserdataProfile> userdataUndo_, userdataRedo_;
    struct UserdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<UserdataEntry> entries;
        userdata::Store liveRestore;
        userdata::Store liveGuard;
        bool guardLive = false;
    };
    std::vector<UserdataSnapshot> userdataSessionUndo_,
        userdataSessionRedo_;
    // Tcdata profile + live catalog (persisted) + session (not
    // persisted). Live layer is inert catalog data, never
    // rendered, no clock/source/device, enabled fires nothing.
    TcdataProfile tcdataProfile_;
    tcdata::CueRegistry tcdataLive_{tcdata::EncodeProfile{}};
    tcdata::CueFilter tcdataFilter_{};
    int tcdataSortIdx_ = 2;
    bool tcdataDescending_ = false;
    tcdata::BatchResult tcdataBatch_{};
    std::string tcdataBatchOp_;
    bool tcdataBatchSet_ = false;
    tcdata::ImportResult tcdataImportResult_{};
    bool tcdataImportSet_ = false;
    tcdata::CueProposal tcdataProposal_{};
    std::string tcdataPreviewText_;
    std::string tcdataReportText_;
    int tcdataReportFormat_ = 0;
    bool tcdataCaptured_ = false, tcdataHasPreview_ = false;
    std::vector<TcdataEntry> tcdataEntries_;
    std::vector<TcdataProfile> tcdataUndo_, tcdataRedo_;
    struct TcdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<TcdataEntry> entries;
        tcdata::CueRegistry liveRestore;
        tcdata::CueRegistry liveGuard;
        bool guardLive = false;
    };
    std::vector<TcdataSnapshot> tcdataSessionUndo_,
        tcdataSessionRedo_;
    // Beatdata profile + live catalog (persisted) + session
    // (not persisted). Live layer is inert catalog data, never
    // rendered, no audio device/file/playback.
    BeatdataProfile beatdataProfile_;
    beatdata::Catalog beatdataLive_;
    beatdata::Filter beatdataFilter_{};
    int beatdataSortIdx_ = 1;
    bool beatdataDescending_ = false;
    beatdata::BatchResult beatdataBatch_{};
    std::string beatdataBatchOp_;
    bool beatdataBatchSet_ = false;
    beatdata::ImportResult beatdataImportResult_{};
    bool beatdataImportSet_ = false;
    beatdata::ProfileProposal beatdataProposal_{};
    std::string beatdataPreviewText_;
    std::string beatdataReportText_;
    int beatdataReportFormat_ = 0;
    bool beatdataCaptured_ = false, beatdataHasPreview_ = false;
    std::vector<BeatdataEntry> beatdataEntries_;
    std::vector<BeatdataProfile> beatdataUndo_, beatdataRedo_;
    struct BeatdataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<BeatdataEntry> entries;
        beatdata::Catalog liveRestore;
        beatdata::Catalog liveGuard;
        bool guardLive = false;
    };
    std::vector<BeatdataSnapshot> beatdataSessionUndo_,
        beatdataSessionRedo_;
    // Cmddata profile + live library (persisted) + session
    // (not persisted). Live layer is inert catalog data,
    // never rendered, no line executed.
    CmddataProfile cmddataProfile_;
    cmddata::Profile cmddataLive_ = [] {
        cmddata::Profile p;
        p.name = "Default";
        return p;
    }();
    std::string cmddataSearchText_;
    int cmddataKindIdx_ = -1;
    int cmddataSortIdx_ = 3;
    std::vector<std::string> cmddataSearchTags_;
    bool cmddataFavoritesOnly_ = false;
    bool cmddataLockedOnly_ = false;
    cmddata::BatchResult cmddataBatch_{};
    std::string cmddataBatchOp_;
    bool cmddataBatchSet_ = false;
    cmddata::ImportResult cmddataImportResult_{};
    bool cmddataImportSet_ = false;
    cmddata::MacroProposal cmddataProposal_{};
    std::string cmddataPreviewText_;
    std::string cmddataReportText_;
    int cmddataReportFormat_ = 0;
    std::vector<cmddata::CommandLine> cmddataExpansion_;
    std::string cmddataExpansionSource_;
    std::string cmddataRenderName_;
    std::string cmddataRenderText_;
    bool cmddataCaptured_ = false, cmddataHasPreview_ = false;
    std::vector<CmddataEntry> cmddataEntries_;
    std::vector<CmddataProfile> cmddataUndo_, cmddataRedo_;
    struct CmddataSnapshot {
        bool captured = false, hasPreview = false;
        std::vector<CmddataEntry> entries;
        cmddata::Profile liveRestore = [] {
            cmddata::Profile p;
            p.name = "Default";
            return p;
        }();
        cmddata::Profile liveGuard = [] {
            cmddata::Profile p;
            p.name = "Default";
            return p;
        }();
        bool guardLive = false;
    };
    std::vector<CmddataSnapshot> cmddataSessionUndo_,
        cmddataSessionRedo_;
    std::vector<double> executorValues_;
    std::vector<char> executorPresent_;
    std::vector<int> executorSlotForShowSlot_;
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
