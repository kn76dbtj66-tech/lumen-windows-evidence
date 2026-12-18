#pragma once
// LUMEN Track Intelligence — offline, dependency-free, demo-only.
// Preparation workflow: synthetic/owned track -> analysis -> structure ->
// fingerprint enrolment -> timeline show *proposal* (preview/apply/undo,
// never direct mutation of a live show, never any physical output).
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::track {

enum class SectionKind { Intro, Build, Drop, Breakdown, Outro, Verse, Chorus, Unknown };
const char* toString(SectionKind k);
SectionKind sectionKindFromString(const std::string& s);

struct SectionSegment {
    SectionKind kind = SectionKind::Unknown;
    double startSec = 0, endSec = 0;
    double confidence = 0;      // [0,1], heuristic — see provenance
    double meanEnergy = 0;      // mean frame RMS in segment
    double bassRatio = 0;       // [0,1]
    std::string provenance;
    double durationSec() const { return endSec - startSec; }
};

struct BeatGrid {
    double bpm = 0;
    double confidence = 0;
    std::vector<double> beatTimesSec;
    std::vector<double> barTimesSec;   // every 4 beats from first downbeat
    double firstDownbeatSec = 0;
};

// ---- Synthetic track generation (lawful, labelled ground truth) ----
struct SyntheticSpec {
    std::uint64_t seed = 1;
    double bpm = 128.0;
    int sampleRate = 22050;
    int introBars = 4, buildBars = 4, dropBars = 8, breakdownBars = 4, outroBars = 4;
    double rootHz = 110.0;  // A2
    std::string title = "synthetic";
};
struct GroundTruth {
    double bpm = 0;
    std::vector<double> beatTimesSec, barTimesSec;
    std::vector<SectionSegment> sections;
};
struct SyntheticTrack {
    std::vector<float> samples;  // mono, [-1,1]
    int sampleRate = 22050;
    std::string title;
    GroundTruth truth;
};
// Deterministic for a given spec. Kick/bass/hats/melody over a chord loop;
// section energy envelopes make structure recoverable but not trivial.
SyntheticTrack generateSyntheticTrack(const SyntheticSpec& spec = {});

// ---- Analysis ----
struct AnalysisConfig {
    double minBpm = 60.0, maxBpm = 180.0;
    std::size_t waveformBuckets = 512;
    double silenceRms = 0.003;
};
struct TrackAnalysis {
    std::string trackId;
    double durationSec = 0;
    int sampleRate = 0;
    double rms = 0, peak = 0, crestFactorDb = 0;
    double loudnessApproxDbfs = -120;  // RMS-based, NOT BS.1770 LUFS
    double dynamicRangeDb = 0;         // p95-p10 frame RMS, dB
    double silenceRatio = 0;
    double spectralCentroidHz = 0;
    std::string estimatedKey;          // e.g. "A minor"; empty if unknown
    double keyConfidence = 0;
    std::vector<float> waveformPeaks;  // per-bucket peak, for UI drawing
    std::vector<double> onsetTimesSec;
    BeatGrid grid;
    std::vector<SectionSegment> sections;
    std::vector<std::string> warnings;
    std::string provenance;            // honest method trace
    const SectionSegment* sectionAt(double tSec) const;
};
// Returns analysis with warnings (never throws on bad audio). Empty /
// silent / too-short input yields zeroed fields + explicit warnings.
TrackAnalysis analyzeTrack(const std::string& trackId, std::span<const float> samples,
                           int sampleRate, const AnalysisConfig& cfg = {});

// ---- Fingerprint enrolment / recognition (local landmark hashing) ----
struct Landmark { std::uint64_t hash = 0; double timeSec = 0; };
struct Fingerprint {
    std::string trackId;
    double durationSec = 0;
    std::vector<Landmark> landmarks;
    std::string contentDigest;  // hex FNV-1a over landmarks (integrity, not crypto)
};
Fingerprint enrollFingerprint(const std::string& trackId, std::span<const float> samples,
                              int sampleRate);
std::string serializeFingerprint(const Fingerprint& fp);
bool deserializeFingerprint(const std::string& text, Fingerprint& out, std::string& error);

enum class RecognitionState { Recognized, Uncertain, Unknown };
struct RecognitionCandidate {
    std::string trackId;
    std::size_t votes = 0;
    double score = 0;          // votes / query landmarks
    double positionSec = 0;    // estimated query start inside track
};
struct RecognitionResult {
    RecognitionState state = RecognitionState::Unknown;
    std::vector<RecognitionCandidate> candidates;  // ranked
    std::size_t queryLandmarks = 0;
    std::string provenance;
};
class FingerprintIndex {
public:
    void add(Fingerprint fp);                 // re-adding an id replaces it
    bool remove(const std::string& trackId);
    void clear();
    std::size_t size() const { return entries_.size(); }
    std::size_t landmarkCount() const;
    bool contains(const std::string& trackId) const;
    RecognitionResult query(std::span<const float> samples, int sampleRate) const;
    RecognitionResult queryLandmarks(const std::vector<Landmark>& query) const;
private:
    std::vector<Fingerprint> entries_;
};

// ---- Timeline show proposal (AI hook: suggest/preview/apply/teach/explain) ----
struct ProposalOptions {
    double maxStrobeHz = 3.0;       // photosafety cap, hard-clamped to <= 3
    double intensityCap = 0.9;      // [0,1]
    bool allowStrobe = true;
    std::string paletteName = "photon";  // indigo/cyan family
};
struct CueProposal {
    std::string id;
    double timeSec = 0;
    SectionKind section = SectionKind::Unknown;
    double intensity = 0;           // [0,1]
    std::string colorHex;           // "#6366f1" style
    std::string movement;           // e.g. "slow-pan", "beat-snap", "static"
    std::string effect;             // e.g. "pulse", "chase", "wash", "blackout-dip"
    double strobeHz = 0;            // 0 = none; never above the safety cap
    double confidence = 0;
    std::string rationale;          // explainability
};
struct ShowProposal {
    std::string trackId;
    std::vector<CueProposal> cues;
    std::vector<std::string> warnings;
    std::string provenance;
};
ShowProposal proposeShow(const TrackAnalysis& analysis, const ProposalOptions& opt = {});
std::string explainProposal(const ShowProposal& p);

// Preview/apply/reject with undo/redo. Applying only mutates this session's
// cue list (a proposal sandbox) — wiring to a real show is the caller's
// validated-intent step, outside this module.
class ProposalSession {
public:
    explicit ProposalSession(ShowProposal proposal) : proposal_(std::move(proposal)) {}
    const ShowProposal& proposal() const { return proposal_; }
    const std::vector<CueProposal>& appliedCues() const { return applied_; }
    bool applyAll();                       // false if already applied
    bool applyCue(const std::string& cueId);
    bool rejectCue(const std::string& cueId);  // teach signal, recorded
    bool undo();
    bool redo();
    const std::vector<std::string>& teachLog() const { return teachLog_; }
private:
    void pushUndo();
    ShowProposal proposal_;
    std::vector<CueProposal> applied_, rejected_;
    std::vector<std::vector<CueProposal>> undoStack_, redoStack_;
    std::vector<std::string> teachLog_;
};

}  // namespace lumen::track
