#pragma once
// Media content pipeline for LED walls: ingest validation against the wall
// format, codec/container compatibility, storage & transfer sizing,
// transcode planning, playlist timelines, SMPTE timecode conversion and
// checksum manifests. Planning arithmetic only -- no media is decoded,
// transcoded or played (demo mode).
#include "lumen/led5/common.hpp"
#include "lumen/led5/transport.hpp"  // Chroma

namespace lumen::led5 {

enum class Codec { H264, H265, ProRes, Hap, Dnxhd, Mjpeg, Uncompressed, Unknown };
enum class Container { Mp4, Mov, Mkv, Avi, Mxf, Raw, Unknown };
enum class ColorSpace { Rec709, Rec2020, Srgb, Unknown };
enum class TransferFn { Gamma22, Srgb, Pq, Hlg, Unknown };
const char* toString(Codec c);
const char* toString(Container c);
// Container/codec pairing a typical playback chain accepts.
bool codecFitsContainer(Codec codec, Container container);
// Planning bits-per-pixel for a visually-lossless-ish encode at typical
// show-content quality (advisory; real rates depend on content).
double codecBitsPerPixel(Codec c);

struct MediaAsset {
    std::string id;
    std::string filename;
    int width = 1920, height = 1080;
    double fps = 60.0;
    int bitDepth = 8;
    Chroma chroma = Chroma::Yuv420;
    Codec codec = Codec::H265;
    Container container = Container::Mp4;
    double bitrateMbps = 0.0;   // 0 = derive from codec bpp estimate
    double durationSec = 0.0;
    int audioChannels = 0;
    int audioSampleRateHz = 0;
    ColorSpace colorSpace = ColorSpace::Rec709;
    TransferFn transfer = TransferFn::Gamma22;
    std::string checksumHex;    // as supplied by the ingest tool, may be empty
};
struct WallFormat {
    int width = 1920, height = 1080;
    double fps = 60.0;
    bool hdr = false;
};
struct IngestVerdict {
    std::string assetId;
    bool playable = false;       // no errors
    bool nativeResolution = false;
    bool nativeFps = false;
    double scaleFactor = 0.0;    // asset width / wall width
    double effectiveBitrateMbps = 0.0;
    IssueList issues;
};
// Checks resolution/aspect vs wall, fps divisibility (judder), codec vs
// container, HDR metadata completeness, bitrate sanity vs the codec
// estimate, and basic audio sanity. Warnings never block playback.
IngestVerdict validateIngest(const MediaAsset& a, const WallFormat& wall);
double effectiveBitrateMbps(const MediaAsset& a);
double fileSizeGB(const MediaAsset& a);  // decimal GB, 0 if unknown duration

struct StoragePlan {
    double libraryGB = 0.0;
    double withBackupsGB = 0.0;   // library * copies
    int copies = 1;
    double transferMinutes = 0.0; // one full copy at the link rate
    IssueList issues;
};
// copies follows a 3-2-1 style rule when `copies` >= 3 (flagged in text);
// transfer time applies `linkEfficiency` (0..1) to the nominal rate.
StoragePlan planStorage(const std::vector<MediaAsset>& assets, int copies,
                        double linkMbps, double linkEfficiency = 0.85);

struct TranscodeJob {
    std::string assetId;
    double outputBitrateMbps = 0.0;
    double outputSizeGB = 0.0;
    double encodeMinutes = 0.0;
};
struct TranscodePlan {
    std::vector<TranscodeJob> jobs;  // input order
    double totalOutputGB = 0.0;
    double totalEncodeMinutes = 0.0;  // sequential; divide by parallel jobs
    IssueList issues;
};
// Re-encode to the wall format/codec. `realtimeFactor` > 1 means faster
// than realtime (e.g. 2.0 = half the clip duration).
TranscodePlan planTranscode(const std::vector<MediaAsset>& assets,
                            const WallFormat& wall, Codec targetCodec,
                            double realtimeFactor = 1.0);

// ----------------------------------------------------------------- playlist
struct Clip {
    std::string id;
    double durationSec = 0.0;
    double transitionSec = 0.0;  // crossfade into the *next* clip
    int loopCount = 1;           // plays of this clip before advancing
};
struct TimelineEntry {
    std::string clipId;
    double startSec = 0.0;  // visible start (after incoming crossfade begins)
    double endSec = 0.0;    // start + duration*loops
};
struct Playlist {
    std::vector<TimelineEntry> entries;
    double totalSec = 0.0;  // end of last clip (no trailing transition)
    IssueList issues;
};
// Sequential timeline: each clip starts `transitionSec` (of the previous
// clip) before the previous one ends, i.e. crossfades overlap.
Playlist buildPlaylist(const std::vector<Clip>& clips);
struct CueLookup {
    bool found = false;
    std::string clipId;
    double offsetInClipSec = 0.0;  // within one play of the clip
    int loopIndex = 0;             // 0-based play number
    bool inTransition = false;
};
// Which clip is on the wall at time t. With `loopPlaylist`, t wraps.
CueLookup lookupAt(const Playlist& p, const std::vector<Clip>& clips, double tSec,
                   bool loopPlaylist = false);

struct ScheduledCue {
    std::string id;
    double startSec = 0.0;
    double durationSec = 0.0;
};
struct ScheduleReport {
    std::vector<std::pair<double, double>> gaps;      // (from,to) black spans
    std::vector<std::pair<std::string, std::string>> overlaps;  // cue id pairs
    double coveredSec = 0.0;
    double spanSec = 0.0;
    IssueList issues;
};
// Absolute-time cue schedule: overlaps and uncovered (black) gaps inside
// the first-start..last-end span. Input need not be sorted.
ScheduleReport analyzeSchedule(const std::vector<ScheduledCue>& cues);

// ----------------------------------------------------------------- timecode
struct Timecode {
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    bool dropFrame = false;
};
// SMPTE frame count <-> timecode. Drop-frame applies to 29.97 (30000/1001)
// and 59.94 (60000/1001) nominal rates; other rates are non-drop.
// Negative frame counts / malformed fields yield nullopt.
std::optional<Timecode> framesToTimecode(std::int64_t frames, double fps,
                                         bool dropFrame = false);
std::optional<std::int64_t> timecodeToFrames(const Timecode& tc, double fps);
std::string formatTimecode(const Timecode& tc);  // HH:MM:SS:FF (';' if drop)
std::optional<Timecode> parseTimecode(const std::string& s);

// ----------------------------------------------------------------- checksum
// FNV-1a 64-bit, lowercase 16-hex-digit rendering. Integrity check for
// manifests, not a cryptographic hash.
std::uint64_t fnv1a64(const std::string& data);
std::string fnv1a64Hex(const std::string& data);
struct ManifestEntry {
    std::string filename;
    std::string checksumHex;
    double sizeGB = 0.0;
};
struct ManifestReport {
    std::vector<std::string> ok;
    std::vector<std::string> mismatched;  // present, checksum differs
    std::vector<std::string> missing;     // in manifest, not on disk list
    std::vector<std::string> extra;       // on disk, not in manifest
    IssueList issues;
};
// Compare a manifest against the files actually present (filename ->
// checksum). Case-insensitive hex comparison; duplicates flagged.
ManifestReport verifyManifest(
    const std::vector<ManifestEntry>& manifest,
    const std::vector<std::pair<std::string, std::string>>& presentFiles);

// ------------------------------------------------------------------- export
std::string ingestToCsv(const std::vector<IngestVerdict>& verdicts);
std::string playlistToCsv(const Playlist& p);
std::string mediaReportText(const std::vector<IngestVerdict>& verdicts,
                            const StoragePlan& storage,
                            const Playlist& playlist);
// AI hook (read/suggest/explain only).
std::string explainMedia(const std::vector<IngestVerdict>& verdicts,
                         const StoragePlan& storage);

}  // namespace lumen::led5
