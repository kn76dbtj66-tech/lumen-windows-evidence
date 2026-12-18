#pragma once
// Recognition sync state machine: Unknown -> Uncertain -> Locked, with
// Reacquire after seek/loop/track-change/dropout. Pure simulation-friendly
// logic: monotonic clock is supplied by the caller, no audio device, no
// output. Handles seek, loop wrap, tempo (rate) change, DJ mix crossfade,
// pause/resume as explicit playback events.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lumen::track {

enum class SyncState { Unknown, Uncertain, Locked, Reacquire };
const char* toString(SyncState s);

struct SyncObservation {
    double tMonoSec = 0;        // caller monotonic clock
    std::string trackId;        // empty = no recognition this tick
    double positionSec = 0;     // recognised position inside track
    double confidence = 0;      // [0,1]
    double tempoRatio = 1.0;    // playback rate vs original (1.0 = normal)
};

enum class PlaybackEventKind { Seek, LoopWrap, TempoChange, MixStart, MixEnd, Pause, Resume, TrackChange };
struct PlaybackEvent {
    PlaybackEventKind kind = PlaybackEventKind::Seek;
    double tMonoSec = 0;
    double targetPositionSec = 0;  // Seek / LoopWrap destination
    double tempoRatio = 1.0;       // TempoChange / Resume
    std::string trackId;           // MixStart: incoming; TrackChange: new track
};

struct SyncConfig {
    double uncertainConfidence = 0.35;
    double lockConfidence = 0.55;
    int observationsToLock = 3;        // consistent observations required
    int missesToReacquire = 3;         // bad/missing obs while Locked
    double residualToleranceSec = 0.35;
    double reacquireTimeoutSec = 8.0;  // Reacquire -> Unknown
    double uncertainTimeoutSec = 5.0;
    double lockedSilenceTimeoutSec = 4.0;  // no obs at all -> Reacquire
};

struct SyncTransition {
    double tMonoSec = 0;
    SyncState from = SyncState::Unknown, to = SyncState::Unknown;
    std::string reason;
};

class RecognitionSync {
public:
    explicit RecognitionSync(SyncConfig cfg = {}) : cfg_(cfg) {}
    void observe(const SyncObservation& obs);
    void onEvent(const PlaybackEvent& ev);
    void tick(double tMonoSec);  // timeouts; call regularly
    void reset();

    SyncState state() const { return state_; }
    const std::string& trackId() const { return trackId_; }
    double confidence() const { return confidence_; }
    double tempoRatio() const { return tempoRatio_; }
    double driftPpm() const { return driftPpm_; }
    bool paused() const { return paused_; }
    bool mixing() const { return mixing_; }
    // Predicted track position at a monotonic time; -1 if unknown.
    double predictedPositionSec(double tMonoSec) const;
    const std::vector<SyncTransition>& transitions() const { return transitions_; }
    std::string explain() const;
private:
    void setState(SyncState s, double t, const std::string& reason);
    void anchor(double tMono, double pos, double tempo);
    bool consistentWithPrediction(const SyncObservation& obs) const;

    SyncConfig cfg_;
    SyncState state_ = SyncState::Unknown;
    std::string trackId_, candidateId_, mixIncomingId_;
    double anchorT_ = 0, anchorPos_ = 0, tempoRatio_ = 1.0;
    double confidence_ = 0, driftPpm_ = 0;
    double stateSince_ = 0, lastObsT_ = -1e18, lastGoodT_ = -1e18;
    int consistentCount_ = 0, missCount_ = 0;
    // Candidate run (for lock from Uncertain/Reacquire after a jump):
    double candAnchorT_ = 0, candAnchorPos_ = 0;
    bool paused_ = false, mixing_ = false;
    std::vector<SyncTransition> transitions_;
};

// ---- Simulated playback harness (seek/loop/tempo/mix/dropout) ----
struct SimulationSpec {
    std::string trackId = "sim-track";
    double durationSec = 60.0;
    double startPositionSec = 5.0;
    double observationIntervalSec = 0.5;
    double positionNoiseSec = 0.03;   // deterministic pseudo-noise amplitude
    double baseConfidence = 0.85;
    std::uint64_t seed = 7;
    std::vector<PlaybackEvent> events;              // sorted by tMonoSec
    std::vector<std::pair<double, double>> dropoutWindows;  // [start,end) mono
};
struct SimulationResult {
    double lockLatencySec = -1;        // first Locked time, -1 = never
    double positionMaeSec = -1;        // mean |predicted-true| while Locked
    double maxPositionErrorSec = 0;
    int lockCount = 0, reacquireCount = 0, unknownCount = 0;
    SyncState finalState = SyncState::Unknown;
    std::string finalTrackId;
    std::vector<SyncTransition> transitions;
    std::string provenance;
};
// Ground-truth playback is simulated (position advances at tempoRatio,
// seek/loop jump, pause freezes, mix keeps primary until MixEnd then the
// incoming track becomes truth). Observations carry noise/dropouts.
SimulationResult runSyncSimulation(const SimulationSpec& spec, const SyncConfig& cfg = {});

}  // namespace lumen::track
