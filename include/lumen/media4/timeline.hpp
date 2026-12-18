#pragma once
// LUMEN media4 — multi-track media timeline: clips with trim/split/slip/
// slide/roll/ripple editing, fades, keyframed opacity/transform, markers,
// snapping, undo/redo, validation, serialization and evaluation into an
// ordered layer stack. Pure model: no decoding, no playback device, no
// physical output (demo/virtual only).
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media4 {

enum class TrackKind { Video, Overlay, AudioRef, Control };
std::string toString(TrackKind k);
std::optional<TrackKind> trackKindFromString(const std::string& s);

enum class MarkerKind { Cue, Section, Note, LoopIn, LoopOut };
std::string toString(MarkerKind k);
std::optional<MarkerKind> markerKindFromString(const std::string& s);

// Keyframe in clip-local seconds (0 = clip start on the timeline).
struct ClipKey {
    double tSec = 0;
    double opacity = 1;        // multiplier on clip opacity, 0..1
    double scale = 1;          // uniform scale, >0
    double offsetX = 0;        // normalized canvas units, -1..1
    double offsetY = 0;
    double rotationDeg = 0;
    bool hold = false;         // hold this value until the next key
};

struct Clip {
    std::string id;
    std::string assetId;       // content reference (library id / scheme ref)
    std::string trackId;
    double startSec = 0;       // timeline position of clip head
    double durationSec = 0;    // timeline duration (>0)
    double sourceInSec = 0;    // in-point inside the source media
    double sourceDurationSec = 0; // 0 = unbounded/unknown (still/generative)
    double speed = 1;          // playback rate, >0 (2 = twice as fast)
    bool loop = false;         // wrap source time when it runs past the end
    bool enabled = true;
    double opacity = 1;        // 0..1
    double fadeInSec = 0, fadeOutSec = 0;
    std::string label, colorLabel;
    std::vector<ClipKey> keys; // sorted by tSec (maintained by the timeline)

    [[nodiscard]] double endSec() const { return startSec + durationSec; }
    // Source time shown at timeline time t (assumes t inside the clip).
    // Honours speed and looping; without loop it clamps at the source end
    // when sourceDurationSec is known.
    [[nodiscard]] double sourceTimeAt(double tSec) const;
    // Opacity at t including fades and keyframes; 0 outside the clip.
    [[nodiscard]] double opacityAt(double tSec) const;
    // Interpolated transform key at t (identity-ish when no keys).
    [[nodiscard]] ClipKey transformAt(double tSec) const;
};

struct Track {
    std::string id, name;
    TrackKind kind = TrackKind::Video;
    bool locked = false;   // edits rejected
    bool hidden = false;   // excluded from evaluation
    double opacity = 1;    // track master, 0..1
};

struct Marker {
    std::string id;
    double tSec = 0;
    std::string label;
    MarkerKind kind = MarkerKind::Cue;
    std::string colorLabel;
};

enum class OverlapPolicy {
    Reject,       // fail if the clip would overlap another on its track
    Allow,        // overlaps permitted (later clip wins in evaluation order)
    TrimExisting  // shrink/remove overlapped neighbours to make room
};

struct ActiveClip {
    std::string clipId, assetId, trackId;
    std::size_t trackIndex = 0; // 0 = bottom track
    double localSec = 0;        // seconds into the clip
    double sourceSec = 0;       // source media time to display
    double opacity = 1;         // clip * fades * keys * track, 0..1
    ClipKey transform;          // interpolated key (opacity already applied)
};

struct TimelineIssue {
    std::string code;    // overlap|gap|beyond-source|empty-track|...
    std::string clipId;  // may be empty
    std::string message;
    bool error = false;  // false = warning
};

struct TimelineStats {
    std::size_t tracks = 0, clips = 0, markers = 0;
    double durationSec = 0;
    double coverageSec = 0;  // union of enabled clip spans (any track)
    std::size_t overlaps = 0, gaps = 0;
};

class MediaTimeline {
public:
    explicit MediaTimeline(std::string name = "timeline") : name_(std::move(name)) {}
    [[nodiscard]] const std::string& name() const { return name_; }
    void setName(std::string n) { name_ = std::move(n); }

    // ---- tracks -------------------------------------------------------------
    bool addTrack(Track t, std::string* error = nullptr);
    bool removeTrack(const std::string& id); // also removes its clips
    bool moveTrack(const std::string& id, std::size_t newIndex);
    [[nodiscard]] const Track* track(const std::string& id) const;
    [[nodiscard]] const std::vector<Track>& tracks() const { return tracks_; }
    [[nodiscard]] std::optional<std::size_t> trackIndex(const std::string& id) const;

    // ---- clips --------------------------------------------------------------
    bool addClip(Clip c, OverlapPolicy policy = OverlapPolicy::Reject,
                 std::string* error = nullptr);
    bool removeClip(const std::string& id);
    [[nodiscard]] const Clip* clip(const std::string& id) const;
    [[nodiscard]] const std::vector<Clip>& clips() const { return clips_; }
    [[nodiscard]] std::vector<const Clip*> clipsOnTrack(const std::string& trackId) const;
    [[nodiscard]] std::vector<const Clip*> clipsAt(double tSec) const;

    // Editing operations. All honour locked tracks, push an undo snapshot on
    // success and leave the timeline untouched on failure.
    bool moveClip(const std::string& id, double newStartSec,
                  OverlapPolicy policy = OverlapPolicy::Reject);
    bool moveClipToTrack(const std::string& id, const std::string& trackId,
                         double newStartSec,
                         OverlapPolicy policy = OverlapPolicy::Reject);
    // Trim head/tail by delta seconds (positive delta shortens). With ripple,
    // every later clip on the same track shifts by the same amount.
    bool trimHead(const std::string& id, double deltaSec, bool ripple = false);
    bool trimTail(const std::string& id, double deltaSec, bool ripple = false);
    // Split at timeline time t; the right part gets newId. Returns false when
    // t is not strictly inside the clip.
    bool splitClip(const std::string& id, double tSec, const std::string& newId);
    // Slip: shift the source in-point without moving the clip.
    bool slipClip(const std::string& id, double deltaSec);
    // Slide: move the clip, trimming/extending its immediate neighbours so
    // the track stays butt-joined where it was.
    bool slideClip(const std::string& id, double deltaSec);
    // Roll edit: move the shared edge between two adjacent clips.
    bool rollEdit(const std::string& leftId, const std::string& rightId,
                  double deltaSec);
    bool duplicateClip(const std::string& id, const std::string& newId,
                       double newStartSec,
                       OverlapPolicy policy = OverlapPolicy::Reject);
    // Change speed; keepDuration=false rescales duration so the same source
    // span is shown.
    bool setClipSpeed(const std::string& id, double speed, bool keepDuration = false);
    bool setClipOpacity(const std::string& id, double opacity);
    bool setClipFades(const std::string& id, double fadeInSec, double fadeOutSec);
    bool setClipEnabled(const std::string& id, bool enabled);
    bool addKey(const std::string& clipId, ClipKey key); // replaces same-time key
    bool removeKey(const std::string& clipId, double tSec);
    // Ripple-delete: remove clip and pull later clips on its track earlier.
    bool rippleDelete(const std::string& id);

    // ---- markers ------------------------------------------------------------
    bool addMarker(Marker m, std::string* error = nullptr);
    bool removeMarker(const std::string& id);
    [[nodiscard]] const std::vector<Marker>& markers() const { return markers_; }
    [[nodiscard]] std::vector<Marker> markersInRange(double t0, double t1) const;
    [[nodiscard]] std::optional<Marker> nextMarker(double tSec,
                                                   MarkerKind kind) const;
    [[nodiscard]] std::optional<Marker> nextMarker(double tSec) const;
    // Loop region from the first LoopIn/LoopOut pair, if well-formed.
    [[nodiscard]] std::optional<std::pair<double, double>> loopRegion() const;

    // ---- queries ------------------------------------------------------------
    [[nodiscard]] double durationSec() const; // end of last clip/marker
    // Snap t to the nearest candidate within threshold: clip edges, markers,
    // and (when gridSec>0) grid multiples. Returns t unchanged if none near.
    [[nodiscard]] double snap(double tSec, double thresholdSec = 0.25,
                              double gridSec = 0) const;
    static double quantize(double tSec, double fps); // round to frame grid
    // Gaps on a track between first clip start and last clip end.
    [[nodiscard]] std::vector<std::pair<double, double>>
    gapsOnTrack(const std::string& trackId) const;
    [[nodiscard]] std::vector<TimelineIssue> validate() const;
    [[nodiscard]] TimelineStats stats() const;
    // Ordered bottom-to-top active layers at t (hidden tracks / disabled
    // clips excluded). This is what a compositor would draw.
    [[nodiscard]] std::vector<ActiveClip> evaluate(double tSec) const;
    // Human-readable explanation of what is on screen at t (AI explain hook).
    [[nodiscard]] std::string explainAt(double tSec) const;
    // Suggested fixes for validate() issues (AI suggest hook; never applies).
    [[nodiscard]] std::vector<std::string> suggestFixes() const;

    // ---- undo/redo ----------------------------------------------------------
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    bool undo();
    bool redo();
    void setUndoLimit(std::size_t n) { undoLimit_ = n; }
    void clearHistory() { undo_.clear(); redo_.clear(); }

    // ---- serialization (own escaped text format, round-trippable) -----------
    [[nodiscard]] std::string serialize() const;
    static std::optional<MediaTimeline> deserialize(const std::string& text,
                                                    std::string* error = nullptr);

private:
    struct Snapshot {
        std::vector<Track> tracks;
        std::vector<Clip> clips;
        std::vector<Marker> markers;
        std::string name;
    };
    Snapshot snapshot() const;
    void restore(const Snapshot& s);
    void pushUndo();
    Clip* mutableClip(const std::string& id);
    bool editable(const Clip& c) const; // track exists and not locked
    bool overlapsOnTrack(const Clip& c, const std::string& ignoreId) const;
    void trimNeighboursFor(const Clip& c); // TrimExisting helper

    std::string name_;
    std::vector<Track> tracks_;   // index 0 = bottom
    std::vector<Clip> clips_;
    std::vector<Marker> markers_; // sorted by tSec
    std::vector<Snapshot> undo_, redo_;
    std::size_t undoLimit_ = 100;
};

} // namespace lumen::media4
