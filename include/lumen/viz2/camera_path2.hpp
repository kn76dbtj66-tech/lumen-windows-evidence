#pragma once
// LUMEN viz2 — camera-path depth on top of render2::CameraPath:
// cached arc-length table (O(log n) constant-speed lookup instead of
// render2's 200-sample rescan per query), a playback state machine with
// named markers/cues, look-at modes with critically-damped smoothing and
// angular-rate limiting, keep-out/floor avoidance, path analysis,
// extra generators (figure-eight, dolly-zoom, smoothed flythrough) and
// a text round-trip format. CPU only, demo mode: no physical output.
#include "lumen/render2/camera_path.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::viz2 {
using modules::Aabb;
using modules::Vec3;
using render2::Camera;
using render2::CameraPath;
using render2::LoopMode;

// ------------------------------------------------------- arc-length table
// Precomputed cumulative chord lengths over uniformly time-sampled poses.
// Build once per path edit; sampleByDistance/sampleConstantSpeed are then
// a binary search + one render2 sample, independent of table size.
class ArcLengthTable {
  public:
    ArcLengthTable() = default;
    explicit ArcLengthTable(const CameraPath& path, int samples = 512);
    void rebuild(const CameraPath& path, int samples = 512);
    [[nodiscard]] bool empty() const { return times_.size() < 2; }
    [[nodiscard]] double totalLengthM() const {
        return cum_.empty() ? 0.0 : cum_.back();
    }
    [[nodiscard]] std::size_t sampleCount() const { return times_.size(); }
    // Path time (seconds, in keyframe timebase) at arc distance distM.
    [[nodiscard]] double timeAtDistance(double distM) const;
    [[nodiscard]] double distanceAtTime(double timeSec) const;
    [[nodiscard]] Camera sampleByDistance(double distM) const;
    // Constant ground speed across the whole duration (loop mode honoured
    // by render2::CameraPath::sample for the wrapped time we hand it).
    [[nodiscard]] Camera sampleConstantSpeed(double timeSec) const;
    // Instantaneous ground speed of the *timed* path, m/s (table-derived).
    [[nodiscard]] double speedAt(double timeSec) const;

  private:
    CameraPath path_{};
    std::vector<double> times_; // ascending, front..back key times
    std::vector<double> cum_;   // cumulative metres, same size, cum_[0]=0
};

// ------------------------------------------------------------- markers
struct PathMarker {
    double timeSec = 0.0;
    std::string name;      // cue label, e.g. "chorus-hit"
    std::string payload;   // free-form (cue id, note); may be empty
};

// -------------------------------------------------------------- player
enum class PlayState { Stopped, Playing, Paused, Finished };
const char* toString(PlayState s);

// Deterministic playback clock over a CameraPath. advance() returns the
// markers crossed since the previous position (in travel order), which is
// how the visualizer fires cue-synced camera events. Handles reverse
// rates, Loop wrap and PingPong reflection without dropping markers.
class PathPlayer {
  public:
    PathPlayer() = default;
    explicit PathPlayer(CameraPath path, std::vector<PathMarker> markers = {});

    void setPath(CameraPath path, std::vector<PathMarker> markers = {});
    [[nodiscard]] const CameraPath& path() const { return path_; }
    [[nodiscard]] const std::vector<PathMarker>& markers() const { return markers_; }
    [[nodiscard]] PlayState state() const { return state_; }
    [[nodiscard]] double timeSec() const { return time_; }
    [[nodiscard]] double rate() const { return rate_; }
    [[nodiscard]] double durationSec() const { return path_.duration(); }
    [[nodiscard]] double progress01() const; // 0..1 across duration
    [[nodiscard]] Camera camera() const { return path_.sample(time_); }
    [[nodiscard]] Camera cameraConstantSpeed() const {
        return table_.sampleConstantSpeed(time_);
    }
    [[nodiscard]] const ArcLengthTable& table() const { return table_; }

    void play();                 // from current time (restart if Finished)
    void pause();
    void stop();                 // back to first key time, Stopped
    void seek(double timeSec);   // clamped; does not fire markers
    void setRate(double rate);   // signed, clamped to [-8, 8], 0 allowed
    // Move the clock by dtSec*rate (dtSec clamped >= 0). No-op unless
    // Playing. Returns markers crossed, in the order travelled.
    std::vector<PathMarker> advance(double dtSec);
    // Next marker strictly after the current time (forward travel).
    [[nodiscard]] std::optional<PathMarker> nextMarker() const;

  private:
    CameraPath path_{};
    std::vector<PathMarker> markers_; // sorted by time
    ArcLengthTable table_{};
    PlayState state_ = PlayState::Stopped;
    double time_ = 0.0;
    double rate_ = 1.0;
    int pingDir_ = +1; // current PingPong direction multiplier
};

// --------------------------------------------------------- look-at modes
enum class LookMode {
    Keyframed,   // target comes from the path keys (render2 behaviour)
    FixedTarget, // always look at fixedTarget
    TrackPoint,  // look at a caller-supplied moving point (performer)
    LookAhead,   // look along the path tangent, lookAheadM ahead
};
const char* toString(LookMode m);

struct LookRig {
    LookMode mode = LookMode::Keyframed;
    Vec3 fixedTarget{0, 1.5, 0};
    double lookAheadM = 4.0;
    double posSmoothSec = 0.0;    // critically-damped time constant; 0 = raw
    double targetSmoothSec = 0.0;
    double fovSmoothSec = 0.0;
    double maxAngularDegPerSec = 0.0; // 0 = unlimited pan/tilt rate
    double minHeightM = 0.05;         // floor clamp for the camera
    std::vector<Aabb> keepOut;        // camera pushed out of these boxes
};

struct RigResult {
    Camera camera;
    bool pushedOut = false;     // keep-out / floor correction applied
    double correctionM = 0.0;   // distance the correction moved the camera
    bool angularClamped = false;
};

// Stateful rig: feed it the raw path camera each frame; it applies the
// look mode, smoothing (frame-rate independent), angular-rate limiting and
// collision push-out. reset() snaps state to the next input (cut, no lag).
class CameraRig2 {
  public:
    explicit CameraRig2(LookRig cfg = {}) : cfg_(std::move(cfg)) {}
    void setConfig(LookRig cfg) { cfg_ = std::move(cfg); }
    [[nodiscard]] const LookRig& config() const { return cfg_; }
    void reset() { primed_ = false; }
    // trackPoint only used in TrackPoint mode; tangent only in LookAhead
    // (pass path direction of travel; zero vector falls back to Keyframed).
    RigResult update(const Camera& raw, double dtSec,
                     Vec3 trackPoint = {}, Vec3 tangent = {});

  private:
    LookRig cfg_;
    bool primed_ = false;
    Vec3 pos_{}, posVel_{}, tgt_{}, tgtVel_{};
    double fov_ = 50.0, fovVel_ = 0.0;
    Vec3 prevDir_{0, 0, -1};
};

// Tangent (unit direction of travel) of a path at a time, numeric.
Vec3 pathTangent(const CameraPath& path, double timeSec, double epsSec = 0.05);
// Push a point out of axis-aligned boxes (nearest face) + floor clamp.
// Returns corrected point; correctionM receives the total move distance.
Vec3 resolveKeepOut(Vec3 p, const std::vector<Aabb>& boxes, double minHeightM,
                    double* correctionM = nullptr);

// ------------------------------------------------------------ analysis
struct PathAnalysis {
    double durationSec = 0, lengthM = 0;
    double maxSpeedMps = 0, meanSpeedMps = 0;
    double maxAccelMps2 = 0, maxJerkMps3 = 0;
    double maxAngularDegPerSec = 0;
    double minHeightM = 0, maxHeightM = 0;
    double minClearanceM = -1; // to keep-out boxes; -1 = none supplied
    double fovMinDeg = 0, fovMaxDeg = 0;
    std::vector<std::string> warnings; // human-readable, EN
};
PathAnalysis analyzePath(const CameraPath& path,
                         const std::vector<Aabb>& keepOut = {},
                         int samples = 400);

// ----------------------------------------------------------- generators
// Figure-eight (lemniscate) around a centre, always facing the centre.
CameraPath presetFigureEight(Vec3 center, double widthM, double depthM,
                             double heightM, double durationSec = 24.0);
// Dolly-zoom ("vertigo"): camera dollies from->to while FOV compensates so
// the subject at `subject` keeps a constant angular size.
CameraPath presetDollyZoom(Vec3 from, Vec3 to, Vec3 subject,
                           double fovAtFromDeg = 35.0,
                           double durationSec = 8.0);
// Smooth flythrough through waypoints (keys at equal time spacing, targets
// look ahead to the next waypoint blended toward stageCenter).
CameraPath presetFlythrough(const std::vector<Vec3>& waypoints,
                            Vec3 stageCenter, double durationSec = 16.0,
                            double fovDeg = 50.0);

// -------------------------------------------------------- serialization
// Line format "LUMEN-CAMPATH2" (name/loop/aspect, key + marker lines).
// parse returns nullopt + error text on malformed input; never throws.
std::string serializePath(const CameraPath& path,
                          const std::vector<PathMarker>& markers = {});
struct ParsedPath {
    CameraPath path;
    std::vector<PathMarker> markers;
};
std::optional<ParsedPath> parsePath(const std::string& text,
                                    std::string* error = nullptr);

} // namespace lumen::viz2
