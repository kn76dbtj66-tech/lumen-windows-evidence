#pragma once
// LUMEN media4 — virtual codec/transcode planning: codec profiles, size and
// bitrate estimation, playback-load scoring, profile recommendation,
// conform (scale/crop/pad + frame-rate conversion) planning, HDR metadata
// validation, signal-bandwidth checks and a deterministic transcode job
// queue simulation. Planning math only: nothing is encoded or decoded,
// no file is opened, no physical output (demo/virtual only).
#include "lumen/media2/content.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media4 {

// ---- codec profiles ---------------------------------------------------------
enum class CodecFamily { IntraFrame, InterFrame, Lossless, StillImage };
std::string toString(CodecFamily f);

struct CodecProfile {
    std::string id;            // "hap", "prores422", "h264", "png", ...
    std::string name;
    CodecFamily family = CodecFamily::InterFrame;
    double bitsPerPixel = 0.1; // at quality 1.0, per frame pixel
    bool supportsAlpha = false;
    bool supportsHdr = false;
    int maxWidth = 7680, maxHeight = 4320;
    double maxFps = 120;
    int bitDepth = 8;
    double decodeCost = 1;     // relative CPU/GPU decode load per megapixel
    bool gpuFriendly = false;  // hardware decode path exists (planning flag)
    bool seekFriendly = false; // intra-frame / dense keyframes
};
[[nodiscard]] const std::vector<CodecProfile>& builtinProfiles();
const CodecProfile* findProfile(const std::string& id);

// ---- estimation -------------------------------------------------------------
struct MediaSpec {
    int width = 1920, height = 1080;
    double fps = 25;
    double durationSec = 0;    // 0 = still
    bool hasAlpha = false;
    bool isHdr = false;
    int bitDepth = 8;
};
MediaSpec specOf(const media2::MediaAsset& a);

struct SizeEstimate {
    double bitrateMbps = 0;
    std::int64_t bytes = 0;
    double bytesPerMinute = 0;
};
// quality scales bitsPerPixel (0.25 draft .. 2 archival).
SizeEstimate estimateSize(const MediaSpec& spec, const CodecProfile& profile,
                          double quality = 1.0);
// Playback load score: >1 means a single stream exceeds the reference
// decoder budget (decodeCost * megapixels * fps / 60, normalized).
double playbackLoad(const MediaSpec& spec, const CodecProfile& profile);
std::size_t maxSimultaneousStreams(const MediaSpec& spec,
                                   const CodecProfile& profile,
                                   double budget = 4.0);

struct RecommendConstraints {
    bool needAlpha = false;
    bool needHdr = false;
    bool needSeek = false;         // scrubbing / random access heavy show
    double maxBitrateMbps = 0;     // 0 = unbounded (storage/link limit)
    double maxLoad = 0;            // 0 = unbounded (decoder budget)
    double quality = 1.0;
};
struct ProfileChoice {
    std::string profileId;
    double score = 0;              // higher = better fit
    SizeEstimate estimate;
    double load = 0;
    std::string rationale;
};
// Ranked best-first; profiles violating hard constraints are excluded.
std::vector<ProfileChoice> recommendProfiles(const MediaSpec& spec,
                                             const RecommendConstraints& c);

// ---- compatibility & conform ------------------------------------------------
struct CompatIssue {
    std::string code;   // alpha|hdr|resolution|fps|bitdepth|load|bitrate
    std::string message;
    bool blocking = false;
};
std::vector<CompatIssue> checkCompatibility(const MediaSpec& spec,
                                            const CodecProfile& profile,
                                            const RecommendConstraints& c = {});

enum class ConformMode { Stretch, FitPad, FillCrop, IntegerScale };
std::string toString(ConformMode m);
struct ConformPlan {
    ConformMode mode = ConformMode::FitPad;
    int outWidth = 0, outHeight = 0;         // encoded canvas (even dims)
    int contentWidth = 0, contentHeight = 0; // picture inside the canvas
    int padX = 0, padY = 0;                  // letterbox offsets
    double scale = 1;
    double cropShare = 0;                    // source area cropped away 0..1
    bool needsPad = false, needsCrop = false;
    std::string summary;
};
// Plan conforming src into a target canvas; dimensions rounded to even
// (codec macroblock requirement) unless the profile is a still image.
ConformPlan planConform(const MediaSpec& src, int targetW, int targetH,
                        ConformMode mode = ConformMode::FitPad,
                        bool evenDimensions = true);

struct FpsPlan {
    double srcFps = 0, dstFps = 0;
    bool exact = false;          // integer ratio, no judder
    // Per output frame over one pattern cycle: source frame index offset.
    std::vector<int> pattern;
    double duplicatedShare = 0;  // output frames repeating the previous
    double droppedShare = 0;     // source frames never shown
    std::string summary;
};
FpsPlan planFpsConversion(double srcFps, double dstFps);

// ---- HDR metadata & signal bandwidth ----------------------------------------
struct HdrMetadata {
    double masteringMaxNits = 1000;
    double masteringMinNits = 0.0001;
    double maxCll = 0;   // max content light level, nits (0 = unknown)
    double maxFall = 0;  // max frame-average light level, nits
    std::string transfer; // "pq" | "hlg" | "gamma"
    std::string primaries; // "rec2020" | "rec709" | "p3"
};
std::vector<std::string> validateHdr(const HdrMetadata& h);

enum class ChromaSubsampling { S444, S422, S420, Mono };
double bitsPerPixelRaw(ChromaSubsampling s, int bitDepth);
// Uncompressed signal bandwidth in Gbit/s (active picture only).
double rawSignalGbps(int w, int h, double fps, ChromaSubsampling s,
                     int bitDepth);
struct LinkTier { std::string name; double gbps = 0; };
[[nodiscard]] const std::vector<LinkTier>& linkTiers();
// Smallest tier that carries the signal with 20% blanking overhead, if any.
std::optional<LinkTier> smallestLinkFor(double activeGbps);

// ---- transcode job queue (simulation) ---------------------------------------
enum class JobState { Queued, Running, Done, Failed, Cancelled, Blocked };
std::string toString(JobState s);

struct TranscodeJob {
    std::string id, assetId;
    MediaSpec src;
    std::string profileId;
    int dstWidth = 0, dstHeight = 0; // 0 = keep source size
    double dstFps = 0;               // 0 = keep source fps
    double quality = 1.0;
    int priority = 0;                // higher runs first
    std::vector<std::string> dependsOn;
    JobState state = JobState::Queued;
    double progress = 0;             // 0..1
    std::string error;
    [[nodiscard]] MediaSpec dstSpec() const;
    // Simulated encode seconds at speedFactor x realtime (intra = faster).
    [[nodiscard]] double simulatedSeconds(double speedFactor = 1.0) const;
};

struct ScheduleEntry {
    std::string jobId;
    int worker = 0;
    double startSec = 0, endSec = 0;
};
struct QueueForecast {
    double makespanSec = 0;
    std::int64_t totalOutputBytes = 0;
    std::size_t jobs = 0;
    std::vector<ScheduleEntry> schedule; // deterministic list scheduling
};

class TranscodeQueue {
public:
    bool add(TranscodeJob job, std::string* error = nullptr);
    bool remove(const std::string& id);
    [[nodiscard]] const TranscodeJob* job(const std::string& id) const;
    [[nodiscard]] const std::vector<TranscodeJob>& jobs() const { return jobs_; }
    bool cancel(const std::string& id);   // queued/running -> Cancelled
    bool retry(const std::string& id);    // failed/cancelled -> Queued
    // Deterministic forecast: priority + dependency aware list scheduling
    // over `workers` parallel encoders.
    [[nodiscard]] QueueForecast forecast(int workers = 2,
                                         double speedFactor = 1.0) const;
    // Advance the simulation by dt seconds of wall time: starts ready jobs
    // on free workers, progresses running ones, completes/fails them.
    // failJobIds forces those jobs to fail when they would complete.
    void tick(double dtSec, int workers = 2, double speedFactor = 1.0,
              const std::vector<std::string>& failJobIds = {});
    [[nodiscard]] std::size_t countInState(JobState s) const;
    [[nodiscard]] bool allSettled() const; // no queued/running/blocked
    [[nodiscard]] std::string report() const;
private:
    std::vector<TranscodeJob> jobs_;
    bool dependenciesDone(const TranscodeJob& j) const;
    bool dependenciesFailed(const TranscodeJob& j) const;
};

} // namespace lumen::media4
