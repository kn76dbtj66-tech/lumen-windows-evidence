#pragma once
// LUMEN fx2 editor — effect-editor model API wired to the real phaser
// engine (S14.01 engine side) + audio-reactive modulation (M6.08).
//
// This is the model a QML effect-editor page binds to: it owns a DRAFT
// phaser (what the operator is editing / previewing) and an APPLIED
// phaser (what is live on the selection), a selection with a DMX patch,
// validated atomic edit intents, slider-gesture undo coalescing, and a
// renderer that turns draft/applied + audio modulation into an in-memory
// DMX snapshot. DEMO ONLY: snapshots are data, nothing transmits.
//
// Grid phase (CP379): the programmer selgrid/progtools phase-x/phase-y
// preview is consumed here -- applyGridPhases() adopts that ordered
// fixture selection (ids + normalized grid x/y) and sets each fixture's
// explicitPhase, switching the draft distribution to Explicit so the
// phaser evaluation really offsets every fixture by its grid phase.
// Atomic + undoable (selection/patch/draft restored together).
//
// Real patch binding (CP384): bindSelection()/bindPatch() replace the
// sequential demo patch with the caller's real rig patch (fixture id ->
// universe/address/attribute channel offsets, e.g. from the ShowEngine
// fixture list via the bridge) and the Programmer's ordered selection.
// Validation is atomic: every selected fixture must be patched, patch
// entries are unique and inside universe 0..31 / channel 1..512
// (16-bit fine channel included). Grid-phase commits then filter this
// bound patch -- no sequential demo addresses are ever invented; an
// unpatched grid fixture refuses the whole send. Snapshot universes
// grow to cover the bound patch (max 32). TX OFF: data only.
//
// Audio modulation consumes a caller-fed feature stream (simulated here;
// live capture is another slice). Routes map a feature (rms/bass/onset/…)
// onto an effect parameter (size/speed/phase/track bounds/spread) with
// depth, curve, gate and attack/release smoothing. Modulation is
// non-destructive: it renders from a modulated copy, the draft the
// operator authored is never rewritten by audio. Fully deterministic:
// same feature stream + same dt sequence => identical snapshots.
#include "lumen/fx2/phaser.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::fx2::editor {

// ------------------------------------------------------------------ patch
struct AttrChannel {
    AttributeId attribute = attr::Dimmer;
    int offset = 0;      // channels from fixture start address
    bool bits16 = false; // coarse at offset, fine at offset+1
};
struct PatchEntry {
    int fixtureId = 0;
    int universe = 0;        // 0..31
    int startChannel = 1;    // 1..512
    std::vector<AttrChannel> channels;
};

// In-memory DMX frame. Demo data only — no output path exists.
class DmxSnapshot {
public:
    explicit DmxSnapshot(int universes = 1);
    [[nodiscard]] int universes() const noexcept { return static_cast<int>(data_.size()); }
    [[nodiscard]] std::uint8_t at(int universe, int channel1) const noexcept; // 0 if OOB
    void set(int universe, int channel1, std::uint8_t v) noexcept;             // ignored if OOB
    [[nodiscard]] std::uint64_t hash() const noexcept;   // FNV-1a, deterministic
    [[nodiscard]] int diffCount(const DmxSnapshot& o) const noexcept;
    [[nodiscard]] int activeChannels() const noexcept;   // non-zero bytes
    [[nodiscard]] const std::vector<std::array<std::uint8_t, 512>>& data() const noexcept { return data_; }
private:
    std::vector<std::array<std::uint8_t, 512>> data_;
};

// ------------------------------------------------------- audio features
// One analysis frame from the (simulated or, later, live) audio input.
// All levels normalized 0..1 except bpm.
struct AudioFeatures {
    double timeSec = 0.0;
    double rms = 0, peak = 0, bass = 0, mid = 0, high = 0;
    double centroid = 0;   // normalized spectral centroid 0..1
    double onset = 0;      // onset strength 0..1 (spike on transient)
    double beatPhase = 0;  // 0..1 within the beat
    double bpm = 120.0;
};

// Deterministic simulated feature stream: seeded envelopes + beat grid +
// onset spikes, so audio-reactive behaviour is testable without capture.
class SimulatedFeatureStream {
public:
    explicit SimulatedFeatureStream(std::uint32_t seed = 1, double bpm = 120.0);
    [[nodiscard]] AudioFeatures at(double timeSec) const noexcept; // pure
    [[nodiscard]] std::vector<AudioFeatures> render(double startSec, double dt, int frames) const;
private:
    std::uint32_t seed_;
    double bpm_;
};

enum class ModSource { Rms, Peak, Bass, Mid, High, Centroid, Onset, BeatPhase };
enum class ModTarget { Size, SpeedHz, PhaseOffset, Spread, TrackHigh, TrackLow };
enum class ModCurve { Linear, Square, Sqrt, Invert };

struct ModRoute {
    ModSource source = ModSource::Bass;
    ModTarget target = ModTarget::Size;
    int trackIndex = -1;        // for TrackHigh/TrackLow
    double depth = 0.5;         // -2..2, signed amount added (scaled per target)
    double offset = 0.0;        // added before depth scaling of target range
    ModCurve curve = ModCurve::Linear;
    double gate = 0.0;          // source below gate => 0 (then rescaled)
    double attack = 0.6;        // one-pole coeff 0..1 (1 = instant rise)
    double release = 0.15;      // one-pole coeff 0..1 (fall)
    bool onsetRetrigger = false;// onset > 0.7 restarts effect phase
    bool enabled = true;
};

struct ModulatedParams {
    double size = 1, speedHz = 1, phaseOffset = 0, spread = 1;
    bool retriggered = false;
    std::vector<double> routeValues; // smoothed 0..1 per route (diagnostics/UI meters)
};

// ------------------------------------------------------------- edit intents
enum class EditKind {
    Rename, SetSpeedHz, SetSize, SetPhaseOffset, SetRate, SetBlend,
    SetDistribution, AddTrack, RemoveTrack, SetTrackBounds, SetWaveKind,
    AddStep, SetStepValue, SetMode, AddModRoute, RemoveModRoute, SetModDepth
};
struct EditIntent {
    EditKind kind = EditKind::SetSize;
    std::string text;                 // Rename
    double a = 0, b = 0, c = 0;       // numeric params (per kind, see .cpp)
    int index = -1;                   // track/step/route index
    AttributeId attribute = attr::Dimmer;
    WaveKind wave = WaveKind::Sine;
    BlendMode blend = BlendMode::Replace;
    DistributionMode distribution = DistributionMode::Selection;
    PhaserMode mode = PhaserMode::Waveform;
    ModRoute route;                   // AddModRoute
    static EditIntent size(double v) { EditIntent e; e.kind = EditKind::SetSize; e.a = v; return e; }
    static EditIntent speedHz(double v) { EditIntent e; e.kind = EditKind::SetSpeedHz; e.a = v; return e; }
    static EditIntent trackBounds(int i, double lo, double hi) {
        EditIntent e; e.kind = EditKind::SetTrackBounds; e.index = i; e.a = lo; e.b = hi; return e;
    }
};
struct EditResult {
    bool ok = false;
    std::vector<Issue> issues; // errors => nothing changed; warnings ride along
};

// One fixture's grid phase from progtools phase-x/phase-y: phaseDeg is
// wrapped to 0..<360, gridX/gridY are the selgrid coordinates 0..1.
struct GridPhase {
    int fixtureId = 0;
    double phaseDeg = 0.0;
    double gridX = 0.0;
    double gridY = 0.0;
};

// ------------------------------------------------------------- editor session
class EffectEditor {
public:
    // Create an effect on a selection. `base` is row-major
    // [fixtures x draft.attributeList()] at apply/render time if sized so,
    // else zeros are used. Patch may be empty (preview values only).
    EffectEditor(std::vector<FixtureCtx> selection, std::vector<PatchEntry> patch, int universes = 1);

    // --- lifecycle -------------------------------------------------------
    void createEffect(Phaser draft);            // new draft, clears history, dirty
    [[nodiscard]] const Phaser& draft() const noexcept { return draft_; }
    [[nodiscard]] const Phaser& applied() const noexcept { return applied_; }
    [[nodiscard]] bool hasApplied() const noexcept { return hasApplied_; }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    EditResult apply();                          // draft -> applied (undoable)
    void discardDraft();                         // draft := applied (or keep if none)
    bool undo(); bool redo();
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }

    // --- editing ---------------------------------------------------------
    // Validated + atomic: on error the draft is byte-identical to before.
    EditResult edit(const EditIntent& intent);
    // Slider gestures: many live edits between begin/end = ONE undo entry,
    // and every intermediate edit is immediately visible in renderDraft().
    void beginGesture();
    void endGesture();
    [[nodiscard]] std::vector<Issue> validateDraft() const; // phaser + editor warnings

    // --- selection -------------------------------------------------------
    void setSelection(std::vector<FixtureCtx> selection);
    bool addToSelection(FixtureCtx f);           // false if fixtureId already present
    bool removeFromSelection(int fixtureId);
    [[nodiscard]] std::span<const FixtureCtx> selection() const noexcept { return selection_; }
    void setBase(std::vector<double> base) { base_ = std::move(base); }

    // --- real patch / Programmer selection binding (CP384) ---------------
    // Adopt `selection` (ordered, 1..64, unique positive ids) rendered
    // through the real `patch` (full rig patch; every selected fixture
    // must have an entry). Distribution returns to selection order
    // (spread kept), explicit grid phases cleared. Atomic + undoable.
    EditResult bindSelection(std::vector<FixtureCtx> selection,
                             std::vector<PatchEntry> patch);
    // Replace only the patch mapping (selection/draft kept, e.g. before
    // a grid-phase send adopts its own selection). Patch entries are
    // validated; the current selection need not be a subset yet --
    // selectionPatchedCount() reports how much of it the patch covers.
    EditResult bindPatch(std::vector<PatchEntry> patch);
    [[nodiscard]] bool patchBound() const noexcept { return patchBound_; }
    [[nodiscard]] std::span<const PatchEntry> patch() const noexcept { return patch_; }
    [[nodiscard]] int selectionPatchedCount() const noexcept;
    [[nodiscard]] int universes() const noexcept { return universes_; }

    // --- grid phase consumption (progtools phase-x/phase-y) --------------
    // Adopt `phases` as the ordered selection and drive the draft with
    // DistributionMode::Explicit (spread 1, offset 0: the grid degrees
    // are the phase; the spread edit then scales them). `patch` is the
    // caller-owned real mapping (CP384: validated, every grid fixture
    // must be patched -- the C ABI filters the bound patch, it never
    // invents sequential demo addresses). Refuses atomically: empty,
    // >64 fixtures, duplicate/non-positive ids, non-finite phase, grid
    // x/y outside 0..1, unpatched/invalid patch entry. Undoable.
    EditResult applyGridPhases(std::span<const GridPhase> phases,
                               std::vector<PatchEntry> patch);
    // Back to selection-order distribution (spread 1), explicit phases
    // reset, selection/patch kept. Refused when not in grid-phase mode.
    EditResult clearGridPhases();
    [[nodiscard]] bool gridPhaseActive() const noexcept {
        return draft_.distribution.mode == DistributionMode::Explicit;
    }
    [[nodiscard]] int gridPhaseCount() const noexcept {
        return gridPhaseActive() ? static_cast<int>(selection_.size()) : 0;
    }

    // --- clock + rendering (demo snapshot) -------------------------------
    void advance(double dtSec) noexcept;         // phase += speed*rate*dt (draft speed)
    void restartPhase() noexcept { phase_ = 0; }
    [[nodiscard]] double phase() const noexcept { return phase_; }
    // Render at current phase. Attribute values row-major
    // [fixtures x attributes] if `values` non-null.
    [[nodiscard]] DmxSnapshot renderDraft(std::vector<double>* values = nullptr) const;
    [[nodiscard]] DmxSnapshot renderApplied(std::vector<double>* values = nullptr) const;
    [[nodiscard]] DmxSnapshot renderDraftAt(double cyclePhase, std::vector<double>* values = nullptr) const;

    // --- audio-reactive modulation ---------------------------------------
    [[nodiscard]] std::span<const ModRoute> modRoutes() const noexcept { return routes_; }
    // Feed one feature frame: updates smoothing state, returns effective
    // params, and renderModulated() renders draft through them.
    ModulatedParams processAudio(const AudioFeatures& f, double dtSec);
    [[nodiscard]] DmxSnapshot renderModulated(std::vector<double>* values = nullptr) const;
    void resetModulation() noexcept;             // smoothing + envelope to zero
    [[nodiscard]] const ModulatedParams& lastModulated() const noexcept { return lastMod_; }

    // --- AI hooks (offline, deterministic, intent-only) -------------------
    [[nodiscard]] std::string aiRead() const;    // state summary for the copilot
    struct RouteSuggestion { std::vector<ModRoute> routes; double confidence = 0; std::string rationale; };
    [[nodiscard]] RouteSuggestion aiSuggestRoutes(const std::string& intentText) const;
    // Preview a suggestion without applying: snapshot hash + active channels
    // it WOULD produce for a loud frame, vs current. No state mutated.
    struct RoutePreview { std::uint64_t hashBefore = 0, hashAfter = 0; int activeBefore = 0, activeAfter = 0; };
    [[nodiscard]] RoutePreview aiPreviewRoutes(const RouteSuggestion& s, const AudioFeatures& loud) const;
    EditResult aiApplyRoutes(const RouteSuggestion& s); // validated, undoable
    [[nodiscard]] std::string aiExplain() const;

private:
    struct State { Phaser draft, applied; bool hasApplied = false, dirty = false;
                   std::vector<ModRoute> routes;
                   std::vector<FixtureCtx> selection; std::vector<PatchEntry> patch;
                   bool patchBound = false; int universes = 1; };
    [[nodiscard]] State snapshotState() const {
        return {draft_, applied_, hasApplied_, dirty_, routes_, selection_,
                patch_, patchBound_, universes_};
    }
    void restoreState(State s);
    void pushUndo();
    [[nodiscard]] DmxSnapshot render(const Phaser& p, double cyclePhase, double sizeScale,
                                     std::vector<double>* values) const;
    [[nodiscard]] Phaser modulatedPhaser() const; // draft copy with routes applied

    std::vector<FixtureCtx> selection_;
    std::vector<PatchEntry> patch_;
    bool patchBound_ = false;  // patch_ is the real rig patch, not demo
    SelectionBounds bounds_{};
    int universes_ = 1;
    Phaser draft_, applied_;
    bool hasApplied_ = false, dirty_ = false;
    std::vector<ModRoute> routes_;
    std::vector<double> smoothed_;       // per-route one-pole state
    double onsetEnvelope_ = 0;
    ModulatedParams lastMod_{};
    bool haveMod_ = false;
    double phase_ = 0;
    std::vector<double> base_;
    std::vector<State> undo_, redo_;
    bool inGesture_ = false, gesturePushed_ = false;
};

inline constexpr double kEditorPerfBudgetMs1000 = 2.0; // render+snapshot, 1000 fixtures
[[nodiscard]] std::string_view modSourceName(ModSource s) noexcept;
[[nodiscard]] std::string_view modTargetName(ModTarget t) noexcept;

} // namespace lumen::fx2::editor
