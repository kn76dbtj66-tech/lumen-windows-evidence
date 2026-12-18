#pragma once
// LUMEN play4 trigger engine (S12.02) + trigger editor model (S26.02).
//
// One trigger per cue, evaluated in sequence order against a deterministic
// caller-supplied virtual clock (seconds). Kinds:
//   Manual   operator GO (only fires via manualGo(), or manualOverride())
//   Follow   fires followTime s after the previous cue's fade-in completes
//            (previous cue firedAt + its fadeIn + followTime)
//   Timecode fires when a simulated MTC/LTC stream crosses timecodeSec
//            (source must match; stream must be locked: >=2 consistent
//            feeds; seek-back re-arms; only the next cue can fire)
//   Audio    fires on an onset: band level crossing threshold upward,
//            with hysteresis re-arm and a refractory interval
// Firing calls the onFire callback (real cue playback: GO/goto in the
// caller); the engine only advances its current cue when the callback
// accepts (or when no callback is set, standalone). Editor CRUD
// (add/update/remove/enable) is undoable/redoable. Demo only: sources are
// simulated feeds, nothing opens a device or transmits DMX.
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "lumen/play4/play4.hpp"  // FrameRate, Timecode helpers

namespace lumen::play4 {

enum class TriggerKind { Manual, Follow, Timecode, Audio };
enum class TcSource { Mtc, Ltc, Internal };
[[nodiscard]] std::string_view triggerKindName(TriggerKind k) noexcept;
[[nodiscard]] bool triggerKindFromName(std::string_view n, TriggerKind& out);
[[nodiscard]] std::string_view tcSourceName(TcSource s) noexcept;
[[nodiscard]] bool tcSourceFromName(std::string_view n, TcSource& out);

struct CueInfo {  // sequence cue the trigger list refers to
    double number = 1.0;
    std::string name;
    double fadeIn = 0.0;  // follow timing base for the *next* cue
};

struct CueTrigger {
    int id = 0;                 // editor-assigned, stable, >0
    double cueNumber = 1.0;     // unique per list
    TriggerKind kind = TriggerKind::Manual;
    bool enabled = true;
    double followTime = 2.0;    // Follow: s after prev fade completes
    double timecodeSec = 10.0;  // Timecode: TC position (s of day)
    TcSource tcSource = TcSource::Mtc;
    FrameRate frameRate = FrameRate::Fps25;
    double audioThreshold = 0.7;   // Audio: 0..1 onset threshold
    int audioBand = 0;             // 0 bass, 1 mid, 2 high, 3 full
    double audioRefractory = 0.5;  // s between accepted onsets
    std::string manualKey;         // Manual: optional key/button label
    [[nodiscard]] std::string describe() const;
};

struct TriggerEvent {
    double cueNumber = 0.0;
    TriggerKind kind = TriggerKind::Manual;
    double at = 0.0;        // virtual clock when fired
    bool overrideGo = false;
    std::string detail;     // human/AI explain hook
};

struct TriggerStatus {
    bool ok = false;
    std::string error;
    explicit operator bool() const { return ok; }
    static TriggerStatus success() { return {true, {}}; }
    static TriggerStatus fail(std::string e) { return {false, std::move(e)}; }
};

class TriggerEngine {
public:
    // ---- structure / editor (S26.02 CRUD + undo) ----
    void setCues(std::vector<CueInfo> cues);  // sorted by number
    [[nodiscard]] const std::vector<CueInfo>& cues() const { return cues_; }
    [[nodiscard]] const std::vector<CueTrigger>& triggers() const { return triggers_; }
    [[nodiscard]] const CueTrigger* triggerForCue(double cue) const;
    [[nodiscard]] const CueTrigger* triggerById(int id) const;
    TriggerStatus addTrigger(CueTrigger t);       // assigns id if 0
    TriggerStatus updateTrigger(const CueTrigger& t);  // by id
    TriggerStatus removeTrigger(int id);
    TriggerStatus setEnabled(int id, bool on);
    // Editor convenience: cycle kind / nudge the kind's main value
    // (followTime s, timecodeSec s, audioThreshold 0..1). Undoable.
    TriggerStatus cycleKind(int id);
    TriggerStatus adjustValue(int id, double delta);
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string validate() const;  // "" when valid

    // ---- runtime (S12.02) ----
    // onFire(cueNumber) must perform the real GO/goto; return false to veto
    // (engine then stays on the current cue and keeps the trigger armed).
    std::function<bool(double)> onFire;
    void arm(double now);
    void disarm();
    [[nodiscard]] bool armed() const { return armed_; }
    void reset(double now, double currentCue = -1.0);
    // Sync with external playback (operator GO in the console, engine's
    // own follow): sets current cue and (re)schedules a follow next cue.
    void notifyCueFired(double cue, double now);
    [[nodiscard]] double currentCue() const { return currentCue_; }
    [[nodiscard]] double nextCue() const;  // -1 at end / no cues
    [[nodiscard]] double followDeadline() const { return followDeadline_; }
    [[nodiscard]] bool tcLocked() const { return tcLocked_; }
    [[nodiscard]] double lastTc() const { return lastTc_; }
    [[nodiscard]] double lastAudioLevel() const { return lastAudio_; }

    // Deterministic evaluation; each returns events fired by this call.
    std::vector<TriggerEvent> tick(double now);  // follow
    std::vector<TriggerEvent> manualGo(double now);        // Manual next only
    std::vector<TriggerEvent> manualOverride(double now);  // any next cue
    std::vector<TriggerEvent> feedTimecode(TcSource src, double tcSec, double now);
    std::vector<TriggerEvent> feedAudio(const double levels[4], double now);
    [[nodiscard]] std::vector<TriggerEvent> history() const { return history_; }
    [[nodiscard]] std::string describeState(double now) const;

private:
    std::vector<CueInfo> cues_;
    std::vector<CueTrigger> triggers_;
    int nextId_ = 1;
    std::vector<std::vector<CueTrigger>> undo_, redo_;
    bool armed_ = false;
    double now_ = 0.0;
    double currentCue_ = -1.0;
    double currentFiredAt_ = 0.0;
    double followDeadline_ = -1.0;
    // timecode stream state
    double lastTc_ = -1.0, lastTcFeedAt_ = -1e18;
    TcSource lastTcSource_ = TcSource::Mtc;
    int tcConsistent_ = 0;
    bool tcLocked_ = false;
    // audio onset state
    double lastAudio_ = 0.0;
    bool audioAbove_ = false;
    double lastOnsetAt_ = -1e18;
    std::vector<TriggerEvent> history_;

    void pushUndo();
    [[nodiscard]] TriggerStatus checkTrigger(const CueTrigger& t, int ignoreId) const;
    void scheduleFollow();
    std::vector<TriggerEvent> fire(const CueTrigger& t, double now,
                                   bool overrideGo, std::string detail);
};
}  // namespace lumen::play4
