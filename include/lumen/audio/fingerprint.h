#pragma once
// Track fingerprint slice: spectral-peak landmark hashing (Shazam-style
// anchor/target pairs) + temporal-offset voting index with open-set rejection.
// Robustness design (see src/audio/fingerprint.cpp):
//  - RMS gain normalisation, so absolute thresholds become gain-invariant;
//  - band-limited STFT with per-bin temporal-percentile noise-floor
//    subtraction (stationary noise / sustained tones are suppressed, tonal
//    onsets survive);
//  - constellation peak picking (local maxima in time+frequency with a
//    prominence requirement), not transient-frame gating, so losing some
//    peaks degrades votes gracefully instead of breaking whole landmarks;
//  - landmarks combine an anchor peak with pairs of later target peaks
//    (all combinations, so losing one peak keeps the rest), with
//    frequencies quantised to semitones and dt to 4-frame buckets, so small
//    timing/bin jitter still hashes identically;
//  - voting clusters offsets within +-2 frames and reports the vote-weighted
//    centroid as position; recognition requires absolute votes, a score
//    floor and a margin over the runner-up track (open-set rejection).
// This is a local, dependency-free baseline: it recognises enrolled tracks
// from excerpts; it is NOT a commercial catalogue / trained model.
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace lumen::audio {

struct Landmark {
    std::uint64_t hash = 0;   // packed (anchorFreqQ, targetFreqQ, dtBucket)
    std::uint32_t timeFrame = 0;  // anchor peak frame
};
// Frequencies are semitone-quantised (q = round(12*log2(f/55Hz)), clamped
// to [0,127]); dtBucket is the anchor->target frame distance in bucket units.
std::uint64_t packLandmarkHash(std::uint32_t f1q, std::uint32_t f2q, std::uint32_t dtBucket);
// Triple variant: anchor + two targets (more specific, less redundant).
std::uint64_t packLandmarkHash(std::uint32_t f1q, std::uint32_t f2q, std::uint32_t dt1Bucket,
                               std::uint32_t f3q, std::uint32_t dt2Bucket);

struct FingerprintConfig {
    int sampleRate = 44100;
    std::size_t fftSize = 2048;
    std::size_t hopSize = 512;
    double minFreqHz = 70.0;          // analysis band: below/above is mostly
    double maxFreqHz = 5200.0;        // rumble / hiss+hats, not tonal identity
    std::size_t maxPeaksPerFrame = 4;
    double maxPeaksPerSecond = 28.0;  // constellation density cap
    std::uint32_t minTargetDtFrames = 4;
    std::uint32_t maxTargetDtFrames = 110;  // ~1.28 s at hop 512 / 44.1 kHz
    std::size_t fanOut = 8;           // targets paired with each anchor
    std::uint32_t dtBucketFrames = 4; // dt quantisation (jitter tolerance)
    int landmarkTargets = 2;          // 1 = anchor+target pair, 2 = triple
    // Minimum enhanced magnitude of a peak, after RMS normalisation to
    // targetRms (so this is a relative, gain-invariant floor).
    double peakFloor = 0.05;
    double targetRms = 0.25;
    // Per-bin noise floor: temporal percentile of bin magnitude, scaled.
    double noiseFloorPercentile = 0.25;
    double noiseFloorAlpha = 1.0;
};

class FingerprintExtractor {
public:
    explicit FingerprintExtractor(FingerprintConfig cfg = {}) : cfg_(cfg) {}
    std::vector<Landmark> extract(std::span<const float> samples) const;
    const FingerprintConfig& config() const { return cfg_; }
private:
    FingerprintConfig cfg_;
};

enum class MatchState { Recognized, Uncertain, Unknown };

struct Candidate {
    std::string trackId;
    std::size_t votes = 0;        // landmarks agreeing on one temporal offset (+-2 frames)
    double score = 0;             // votes / query landmarks
    double positionSec = 0;       // estimated position of query start in track
};

struct MatchResult {
    MatchState state = MatchState::Unknown;
    std::vector<Candidate> candidates;  // ranked, best first
    std::size_t queryLandmarks = 0;
    std::string provenance;
};

class TrackDatabase {
public:
    explicit TrackDatabase(FingerprintConfig cfg = {}) : cfg_(cfg), extractor_(cfg) {}
    // Enrol from raw samples or pre-extracted landmarks. Re-adding an id replaces it.
    void addTrack(const std::string& id, std::span<const float> samples);
    void addTrackLandmarks(const std::string& id, const std::vector<Landmark>& landmarks);
    MatchResult query(std::span<const float> samples) const;
    MatchResult queryLandmarks(const std::vector<Landmark>& landmarks) const;
    std::size_t trackCount() const { return tracks_.size(); }
    std::size_t indexedLandmarks() const { return indexSize_; }
private:
    struct Entry { std::string id; std::vector<Landmark> landmarks; };
    void rebuildIndex();
    FingerprintConfig cfg_;
    FingerprintExtractor extractor_;
    std::vector<Entry> tracks_;
    std::unordered_map<std::uint64_t, std::vector<std::pair<std::size_t, std::uint32_t>>> index_;
    std::size_t indexSize_ = 0;
};

} // namespace lumen::audio
