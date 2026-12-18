#pragma once
// Beat grid depth: spectral-flux onset envelope, autocorrelation tempo
// estimation with octave-aware candidates, Ellis-style dynamic-programming
// beat tracking (variable interval, tightness penalty), grid queries /
// subdivision / snapping, manual grid editing with undo/redo, tap tempo,
// a causal streaming tracker (phase-locked to detected onsets) and grid
// evaluation metrics (precision/recall/F1) for QA against reference grids.
// Dependency-free C++20; mono float PCM in, no DMX output anywhere.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio3 {

// ---- Onset envelope ------------------------------------------------------
struct OnsetFrame {
    double timeSec = 0.0;    // centre of analysis window
    double flux = 0.0;       // broadband positive spectral flux (log-mag)
    double lowFlux = 0.0;    // < 200 Hz (kick / bass attacks)
    double highFlux = 0.0;   // > 4 kHz (hats / transients)
    double rmsDb = -80.0;
    double bassRatio = 0.0;  // energy < 200 Hz / total
    double centroidHz = 0.0;
};
struct OnsetOptions {
    int fftSize = 2048;
    int hopSize = 512;
};
std::vector<OnsetFrame> extractOnsetEnvelope(std::span<const float> mono, int sampleRate,
                                             OnsetOptions opt = {});
double onsetHopSec(const std::vector<OnsetFrame>& frames);  // median dt, 0 if <2

// ---- Tempo ---------------------------------------------------------------
struct TempoCandidate {
    double bpm = 0.0;
    double score = 0.0;  // normalised autocorrelation comb score [0,~1]
};
struct TempoEstimate {
    double bpm = 0.0;          // 0 = no reliable tempo (silence / too short)
    double confidence = 0.0;   // [0,1], margin over runner-up + peak height
    std::vector<TempoCandidate> candidates;  // best first, octave relatives kept
    std::string provenance;
};
// Autocorrelation of the onset envelope with harmonic comb weighting and a
// log-normal tempo prior centred near 120 BPM (octave disambiguation).
TempoEstimate estimateTempo(const std::vector<OnsetFrame>& frames,
                            double minBpm = 50.0, double maxBpm = 210.0);
TempoEstimate estimateTempoPcm(std::span<const float> mono, int sampleRate,
                               double minBpm = 50.0, double maxBpm = 210.0);

// ---- Beat grid -----------------------------------------------------------
struct Beat {
    double timeSec = 0.0;
    int index = 0;
    double strength = 0.0;    // onset strength at the beat [0,1]
    double confidence = 0.0;  // local regularity + strength [0,1]
    int beatInBar = -1;       // set by downbeat analysis (0 = downbeat)
    int barIndex = -1;
    bool downbeat = false;
};

struct BeatGrid {
    double bpm = 0.0;         // median inter-beat interval
    double confidence = 0.0;  // [0,1]
    double durationSec = 0.0;
    std::vector<Beat> beats;

    bool empty() const { return beats.empty(); }
    double periodSec() const { return bpm > 0 ? 60.0 / bpm : 0.0; }
    // Phase in [0,1): 0 on a beat, interpolated/extrapolated from the grid.
    double phaseAt(double timeSec) const;
    int nearestBeatIndex(double timeSec) const;          // -1 if empty
    std::optional<double> nextBeatTime(double timeSec) const;  // strictly after
    std::optional<double> prevBeatTime(double timeSec) const;
    double snap(double timeSec, double maxDistanceSec = 0.0) const;  // 0 = always
    // Subdivision times (2 = 8ths, 3 = triplets, 4 = 16ths) inside [start,end].
    std::vector<double> subdivisions(int perBeat, double startSec, double endSec) const;
    // Inter-beat interval statistics (tempo stability diagnostics).
    double ibiMeanSec() const;
    double ibiStdSec() const;
};

struct BeatGridOptions {
    double minBpm = 50.0;
    double maxBpm = 210.0;
    double knownBpm = 0.0;    // >0: skip tempo estimation (DJ/grid import)
    double tightness = 60.0;  // DP interval penalty weight (Ellis alpha-like)
    OnsetOptions onset{};
};
// Offline DP tracking. Empty grid (bpm 0) on silence / too-short input.
BeatGrid trackBeats(const std::vector<OnsetFrame>& frames, const BeatGridOptions& opt = {});
BeatGrid analyzeBeatGrid(std::span<const float> mono, int sampleRate,
                         const BeatGridOptions& opt = {});

// ---- Evaluation (QA vs a reference grid) ---------------------------------
struct GridEvaluation {
    double precision = 0.0, recall = 0.0, f1 = 0.0;
    double meanAbsErrorSec = 0.0;
    int matched = 0, estimated = 0, reference = 0;
};
GridEvaluation evaluateBeatGrid(const BeatGrid& grid,
                                const std::vector<double>& referenceTimesSec,
                                double toleranceSec = 0.07);

// ---- Manual editing with undo/redo (grid correction UI / AI intents) -----
class GridEditor {
public:
    explicit GridEditor(BeatGrid grid) : grid_(std::move(grid)) {}
    const BeatGrid& grid() const { return grid_; }
    void shiftAll(double deltaSec);
    bool nudgeBeat(int index, double deltaSec);       // keeps order, min gap 50 ms
    bool insertBeat(double timeSec);
    bool deleteBeat(int index);
    // Rescale tempo keeping the anchor beat fixed in time.
    bool setTempo(double newBpm, int anchorIndex = 0);
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
private:
    void pushUndo();
    void reindex();
    BeatGrid grid_;
    std::vector<BeatGrid> undo_, redo_;
};

// ---- Tap tempo -------------------------------------------------------------
class TapTempo {
public:
    // Returns current BPM estimate (0 until 3 taps). A gap > 2.5 s restarts.
    double tap(double timeSec);
    double bpm() const { return bpm_; }
    double confidence() const;  // from tap interval regularity
    std::size_t tapCount() const { return taps_.size(); }
    void reset();
private:
    std::deque<double> taps_;
    double bpm_ = 0.0;
};

// ---- Streaming (causal) tracker for live input -----------------------------
struct StreamingOptions {
    int sampleRate = 44100;
    double minBpm = 60.0;
    double maxBpm = 200.0;
    double acquireSec = 4.0;   // onset history before first tempo lock
};
struct BeatEvent {
    double timeSec = 0.0;      // stream time of the beat
    double bpm = 0.0;
    double confidence = 0.0;
    bool predicted = false;    // emitted by prediction, not an onset lock
};
// Feed mono PCM in any block size. Onset envelope is computed causally;
// tempo is re-estimated periodically from the recent envelope and a
// phase-locked predictor emits beat events (onset-confirmed when a peak
// lands near the prediction, predicted otherwise so lighting never stalls).
class StreamingBeatTracker {
public:
    explicit StreamingBeatTracker(StreamingOptions opt = {}) : opt_(opt) {}
    void pushSamples(std::span<const float> mono);
    std::vector<BeatEvent> pollBeatEvents();  // drains pending events
    double bpm() const { return bpm_; }
    double confidence() const { return confidence_; }
    double elapsedSec() const { return double(samples_) / opt_.sampleRate; }
    double phaseAt(double timeSec) const;     // [0,1), 0 = beat
    double nextBeatInSec(double timeSec) const;  // -1 if no lock
    std::uint64_t beatCount() const { return beatCount_; }
    std::uint64_t onsetCount() const { return onsetCount_; }
    void setKnownBpm(double bpm);  // DJ sync / tap override; 0 clears
    void reset();
private:
    void processFrame(const OnsetFrame& f);
    void maybeEstimateTempo(double nowSec);
    StreamingOptions opt_;
    std::vector<float> pending_;       // samples not yet framed
    std::uint64_t samples_ = 0;
    std::vector<double> prevMag_;
    std::deque<OnsetFrame> envelope_;  // ~last 16 s
    std::deque<double> fluxHist_;
    double lastOnsetSec_ = -10.0;
    std::uint64_t onsetCount_ = 0;
    double bpm_ = 0.0, confidence_ = 0.0, knownBpm_ = 0.0;
    double lastBeatSec_ = -1.0;        // last emitted beat (stream time)
    double nextPredictedSec_ = -1.0;
    double lastTempoEstSec_ = -10.0;
    std::uint64_t beatCount_ = 0;
    std::vector<BeatEvent> events_;
    OnsetFrame prevFrame_{};
    bool havePrev_ = false;
    double prevFlux_ = 0.0, prevPrevFlux_ = 0.0;
};

// ---- Serialisation ---------------------------------------------------------
std::string beatGridToJson(const BeatGrid& grid);
std::string beatGridToCsv(const BeatGrid& grid);   // time,index,strength,...
bool beatGridFromCsv(const std::string& csv, BeatGrid& out, std::string* error = nullptr);
std::string explainBeatGrid(const BeatGrid& grid);  // AI-hook style summary

}  // namespace lumen::audio3
