// LUMEN fxstop — effect stop / release & stomp semantics (S14.04, Vega).
// Virtual playback-state model only: deterministic virtual clock, no DMX,
// network, RDM or laser output of any kind (TX/RDM/laser BLOCKED, demo).
//
// Semantics (original model, no copied console behaviour):
//  * States: Idle, Running, Stopping (fade-out, phase keeps running),
//    Releasing (phase frozen, value glides to home), Stomped (suppressed
//    by a higher/equal-priority effect, phase keeps running underneath so
//    it can resume in sync when the stomper goes away).
//  * Stop modes: Immediate (contribution removed now), Fade (amplitude
//    scaled to zero over fadeMs with a curve), ReleaseToHome (value glides
//    to the home value over releaseMs, phase frozen).
//  * Stomp: an effect started with stompOnStart stomps Running effects in
//    the same attribute group whose priority <= its own. Manual stomp /
//    unstomp also exist. When a stomper reaches Idle its victims resume
//    (Running) unless they were stopped meanwhile.
//  * Retrigger rules per effect: Restart, Ignore, Toggle, Resume.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fxstop {

enum class State : int { Idle = 0, Running, Stopping, Releasing, Stomped };
enum class StopMode : int { Immediate = 0, Fade, ReleaseToHome };
enum class Retrigger : int { Restart = 0, Ignore, Toggle, Resume };
enum class Curve : int { Linear = 0, Smooth, EaseIn, EaseOut, Exponential };
enum class Wave : int { Sine = 0, Square, Triangle, Ramp };
enum class TriggerResult : int {
    Started = 0, Restarted, Ignored, ToggledOff, Resumed, Rejected
};

const char* stateName(State s);
const char* stopModeName(StopMode m);
const char* retriggerName(Retrigger r);
const char* curveName(Curve c);
const char* waveName(Wave w);
std::optional<State> stateFromName(const std::string& n);
std::optional<StopMode> stopModeFromName(const std::string& n);
std::optional<Retrigger> retriggerFromName(const std::string& n);
std::optional<Curve> curveFromName(const std::string& n);
std::optional<Wave> waveFromName(const std::string& n);

// Deterministic fade curve, t clamped to [0,1], result in [0,1].
double curveValue(Curve c, double t);
// Waveform sample, phase in cycles [0,1), result in [-1,1].
double waveValue(Wave w, double phase);

struct EffectDef {
    std::string id;            // unique, [A-Za-z0-9_-]+
    std::string group;         // attribute group, e.g. "dimmer", "pan"
    int priority = 100;        // 0..1000, higher wins / stomps
    double home = 0.0;         // resting value the effect releases to
    double amplitude = 1.0;    // peak deviation from home (finite, >=0)
    std::int64_t periodMs = 1000;  // one waveform cycle, >0
    Wave wave = Wave::Sine;
    StopMode stopMode = StopMode::Fade;
    std::int64_t fadeMs = 500;     // Fade stop duration, >=0
    std::int64_t releaseMs = 1000; // ReleaseToHome duration, >=0
    std::int64_t fadeInMs = 0;     // attack ramp on start, >=0
    Curve curve = Curve::Smooth;
    Retrigger retrigger = Retrigger::Restart;
    bool stompOnStart = false;     // stomp same-group lower/equal priority
};

struct Effect {
    EffectDef def;
    State state = State::Idle;
    double phase = 0.0;        // cycles [0,1)
    double level = 0.0;        // 0..1 amplitude scale (fade in/out)
    std::string stompedBy;     // effect id when state==Stomped
    std::int64_t startedSeq = 0;   // monotonic start order (tie-break)
    std::int64_t transitionMs = 0; // elapsed in Stopping/Releasing
    std::int64_t transitionTotalMs = 0;
    double transitionFromLevel = 0.0;  // level at stop request
    double transitionFromValue = 0.0;  // value at release request
    std::int64_t fadeInElapsedMs = 0;
    bool stopPendingWhileStomped = false; // stop requested while stomped
    StopMode pendingStopMode = StopMode::Immediate;

    // Current contribution value. Idle/Stomped contribute exactly home
    // (suppressed); Releasing glides transitionFromValue -> home;
    // Running/Stopping = home + amplitude*level*wave(phase).
    double value() const;
    bool active() const { return state != State::Idle; }
};

struct Event {
    std::int64_t atMs = 0;
    std::string effectId;
    std::string kind;  // started/stopped/stomped/resumed/released/...
};

class Engine {
public:
    bool addEffect(const EffectDef& def, std::string* error = nullptr);
    bool removeEffect(const std::string& id, std::string* error = nullptr);
    const Effect* find(const std::string& id) const;
    const std::vector<Effect>& effects() const { return effects_; }
    std::int64_t clockMs() const { return clockMs_; }
    const std::vector<Event>& events() const { return events_; }
    const std::string& lastError() const { return lastError_; }

    // Start / retrigger according to the effect's Retrigger rule.
    TriggerResult trigger(const std::string& id);
    // Explicit start regardless of retrigger rule (Idle/Stomped-safe:
    // starting a stomped effect is Rejected, it must be unstomped first).
    TriggerResult start(const std::string& id);
    // Stop with the effect's own mode, or an explicit mode override.
    // Stopping a Stomped effect records a pending stop: it goes Idle
    // instead of resuming when the stomper leaves (Immediate applies now).
    bool stop(const std::string& id);
    bool stop(const std::string& id, StopMode mode);
    bool stopAll(StopMode mode);
    // Manual stomp: stomper must be Running/Stopping/Releasing, same
    // group, priority >= victim, victim Running. Unstomp resumes victim.
    bool stomp(const std::string& stomperId, const std::string& victimId);
    bool unstomp(const std::string& victimId);

    // Advance the deterministic virtual clock. Negative dt is rejected.
    // Internally sub-stepped at 1 ms granularity boundaries of every
    // transition so results are identical for any chunking of dt.
    bool advance(std::int64_t dtMs);

    int count(State s) const;
    // Winning value for a group: highest priority among non-stomped
    // active effects (ties: latest startedSeq); fallbackHome if none.
    double groupValue(const std::string& group, double fallbackHome) const;
    const Effect* groupWinner(const std::string& group) const;

    // Text encode/decode with FNV-1a checksum; decode is all-or-nothing.
    std::string encode() const;
    bool decode(const std::string& text, std::string* error = nullptr);
    std::uint32_t checksum() const;  // over canonical state (no checksum line)
    std::string summary() const;

    // Scripted demo used by the bridge (virtual only). seedDemo builds
    // 3 effects; demoStep walks stop/stomp/release/retrigger stages and
    // returns the stage index reached (cycles). demoStage() peeks.
    void seedDemo();
    int demoStep();
    int demoStage() const { return demoStage_; }

private:
    Effect* findMut(const std::string& id);
    void log(const std::string& id, const std::string& kind);
    void beginStart(Effect& e, bool restartPhase);
    void applyStompOnStart(Effect& e);
    void finishToIdle(Effect& e, const char* kind);
    void releaseVictimsOf(const std::string& stomperId);
    void stepOneMs();

    std::vector<Effect> effects_;
    std::vector<Event> events_;
    std::int64_t clockMs_ = 0;
    std::int64_t seq_ = 0;
    int demoStage_ = 0;
    std::string lastError_;
};

bool validId(const std::string& id);
std::uint32_t fnv1a(const std::string& s);

}  // namespace lumen::fxstop
