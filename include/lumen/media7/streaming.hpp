#pragma once
// LUMEN media7 — streaming / recording planning depth: ABR ladder
// generation and validation, segment/GOP planning, adaptive-bitrate
// playback simulation over a caller-supplied throughput trace, VBV buffer
// checks, glass-to-glass latency budgets, protocol profile suggestion
// (suggest-only) and recording file-rotation/storage planning.
// Planning/simulation only: no network traffic, no encoder, no file is
// written and no stream is opened (demo/virtual only).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media7 {

struct AbrRung {
    int width = 0, height = 0;
    double fps = 25;
    int videoKbps = 0;
    int audioKbps = 128;
    bool operator==(const AbrRung&) const = default;
    [[nodiscard]] int totalKbps() const { return videoKbps + audioKbps; }
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string name() const;  // 1920x1080p25@6000k
};
// Bits-per-pixel heuristic for a target quality tier (0=low..1=high).
double bitsPerPixelFor(double quality01);
// Ladder from source size down: standard heights <= source, aspect kept,
// even dimensions, bitrates strictly increasing with resolution and the
// top rung capped at maxTotalKbps. rungCount clamped 1..10.
std::vector<AbrRung> generateLadder(int sourceWidth, int sourceHeight,
                                    double fps, int maxTotalKbps,
                                    int rungCount = 5,
                                    double quality01 = 0.6);
// Structural checks: sorted by bitrate, no duplicates, aspect drift,
// fps consistency, audio present on every rung.
std::vector<std::string> validateLadder(const std::vector<AbrRung>& ladder);

// ---- segments / GOP -------------------------------------------------------------
struct SegmentPlan {
    int segmentCount = 0;
    double segmentSec = 0;
    double lastSegmentSec = 0;
    int keyframesPerSegment = 0;
    std::int64_t totalKeyframes = 0;
    bool aligned = false;  // segment is a whole multiple of the GOP
    std::vector<std::string> warnings;
};
SegmentPlan planSegments(double durationSec, double segmentSec, double gopSec);

// ---- VBV ---------------------------------------------------------------------------
struct VbvCheck {
    bool ok = false;
    double bufferSec = 0;      // buffer size expressed in seconds of bitrate
    double peakKbps = 0;       // peakFactor * average
    std::vector<std::string> warnings;
};
// Checks a VBV/HRD-style buffer can absorb peakFactor bursts.
VbvCheck checkVbv(int averageKbps, int bufferKbits, double peakFactor = 1.5);

// ---- ABR simulation ------------------------------------------------------------------
struct AbrSimResult {
    int switches = 0;
    int upSwitches = 0, downSwitches = 0;
    double rebufferSec = 0;
    int rebufferEvents = 0;
    double averageKbps = 0;    // time-weighted chosen rung bitrate
    double minBufferSec = 0, finalBufferSec = 0;
    int finalRung = 0;         // index into the ladder as given
    std::vector<int> rungPerSegment;
    std::vector<std::string> warnings;
};
// Segment-based player: each segment downloads at the trace throughput for
// that second (trace repeats its last value), playback drains the buffer
// in real time. Rung choice: highest rung <= safetyFactor * smoothed
// throughput, with a startup rung = lowest. Ladder need not be sorted.
AbrSimResult simulateAbr(const std::vector<AbrRung>& ladder,
                         const std::vector<double>& throughputKbpsPerSec,
                         double segmentSec = 4, double safetyFactor = 0.85,
                         int segmentCount = 60, double maxBufferSec = 30);

// ---- latency ---------------------------------------------------------------------------
struct LatencyStage {
    std::string name;
    double ms = 0;
};
struct LatencyBudget {
    double totalMs = 0;
    std::string classification;  // ultra-low / low / standard / broadcast
    std::string bottleneck;      // slowest stage name
    std::vector<std::string> warnings;
};
LatencyBudget latencyBudget(const std::vector<LatencyStage>& stages);

enum class StreamProtocol { Rtmp, Srt, WebRtc, Hls, Dash };
std::string toString(StreamProtocol p);
std::optional<StreamProtocol> streamProtocolFromString(const std::string& s);
struct ProtocolProfile {
    StreamProtocol protocol = StreamProtocol::Hls;
    double typicalLatencyMs = 0;  // planning estimate, not a measurement
    bool udpBased = false;
    bool adaptive = false;        // ABR ladder friendly
    std::string note;
};
std::vector<ProtocolProfile> protocolProfiles();
// Suggest-only: lowest-latency profile meeting the ceiling (and ABR need).
struct ProtocolSuggestion {
    std::optional<StreamProtocol> protocol;
    std::string reason;
};
ProtocolSuggestion suggestProtocol(double maxLatencyMs, bool needAdaptive);

// ---- recording ---------------------------------------------------------------------------
struct RecordingPlan {
    std::int64_t totalBytes = 0;
    int fileCount = 0;
    std::int64_t bytesPerFile = 0;   // full files
    std::int64_t lastFileBytes = 0;
    double hoursPerTerabyte = 0;
    std::vector<std::string> warnings;
};
// File rotation: split a recording of totalKbps into <= maxFileMB files.
RecordingPlan planRecording(double durationSec, int totalKbps,
                            double maxFileMB = 4096);
// Storage needed for `days` of continuous recording at totalKbps.
double storageTerabytes(int totalKbps, double days);

} // namespace lumen::media7
