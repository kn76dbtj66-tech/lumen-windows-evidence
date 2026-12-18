#pragma once
// LUMEN media2 — media-server engine tying content + generative shaders +
// mapping zones together: layers with transport, transitions, media cues,
// grand master / blackout / freeze. Virtual frames only (demo mode): asset
// frames are deterministic placeholder slates — no decoder, no capture,
// no display/projector output.
#include "lumen/media2/content.hpp"
#include "lumen/media2/mapping.hpp"
#include "lumen/media2/shaders.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media2 {

enum class TransportState { Stopped, Playing, Paused };
enum class LoopMode { Off, Loop, PingPong };
enum class TransitionKind { Cut, Crossfade, DipToBlack };
std::string toString(TransportState s);
std::string toString(LoopMode m);
std::string toString(TransitionKind k);

struct Transport {
    TransportState state = TransportState::Stopped;
    double positionSec = 0;   // within trimmed media
    double speed = 1.0;       // -4..4 (negative = reverse)
    LoopMode loop = LoopMode::Loop;
    int direction = 1;        // ping-pong internal
    void play() { state = TransportState::Playing; }
    void pause() { if (state == TransportState::Playing) state = TransportState::Paused; }
    void stop() { state = TransportState::Stopped; positionSec = 0; direction = 1; }
    void seek(double sec, double duration);
    // Advance by dt; returns true if it wrapped/ended this step.
    bool advance(double dt, double duration);
    [[nodiscard]] double normalized(double duration) const {
        return duration > 0 ? positionSec / duration : 0;
    }
};

struct MediaLayer {
    std::string id, name;
    std::string assetId;                 // content assignment (may be empty)
    std::optional<ShaderKind> shader;    // generative assignment (wins if set)
    ShaderParams shaderParams{};
    std::string zoneId;                  // mapping zone; "" = full frame
    Transport transport{};
    double opacity = 1.0;
    ledvideo::BlendMode blend = ledvideo::BlendMode::Normal;
    bool enabled = true, solo = false, locked = false;
    ledvideo::ColorAdjust adjust{};
    // Transition state (from previous visual to current).
    TransitionKind transition = TransitionKind::Crossfade;
    double transitionSec = 0.5, transitionT = 1.0; // t: 0 start .. 1 done
    std::optional<ledvideo::Frame> fadeFrom;       // snapshot at trigger
};

struct MediaCue {
    std::string id, name;
    struct Assignment { std::string layerId, assetId;
                        std::optional<ShaderKind> shader;
                        ShaderParams shaderParams{};
                        double opacity = 1.0; bool enabled = true; };
    std::vector<Assignment> assignments;
    TransitionKind transition = TransitionKind::Crossfade;
    double fadeSec = 1.0;
    double holdSec = 0;      // auto-follow after hold (0 = manual)
    std::string notes;
};

struct ServerStats {
    std::uint64_t framesRendered = 0, cuesFired = 0, transitionsDone = 0;
    std::size_t layersActive = 0, layersMissingContent = 0;
    double lastRenderMs = 0; // measured wall time of last render()
};

class MediaServer {
public:
    MediaServer(int width = 640, int height = 360);
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    bool resize(int w, int h);

    ContentLibrary& library() { return library_; }
    [[nodiscard]] const ContentLibrary& library() const { return library_; }
    MappingLayout& layout() { return layout_; }
    [[nodiscard]] const MappingLayout& layout() const { return layout_; }

    bool addLayer(MediaLayer layer, std::string* error = nullptr);
    bool removeLayer(const std::string& id);
    [[nodiscard]] MediaLayer* layer(const std::string& id);
    [[nodiscard]] const std::vector<MediaLayer>& layers() const { return layers_; }
    bool moveLayer(const std::string& id, int delta);

    // Assign content/shader to a layer, starting its transition from a
    // snapshot of what the layer currently shows. Records a play.
    bool assignAsset(const std::string& layerId, const std::string& assetId,
                     TransitionKind tr = TransitionKind::Crossfade, double fadeSec = 0.5);
    bool assignShader(const std::string& layerId, ShaderKind kind, ShaderParams params = {},
                      TransitionKind tr = TransitionKind::Crossfade, double fadeSec = 0.5);
    bool clearLayer(const std::string& layerId, double fadeSec = 0.5);

    bool addCue(MediaCue cue, std::string* error = nullptr);
    [[nodiscard]] const std::vector<MediaCue>& cues() const { return cues_; }
    bool fireCue(const std::string& cueId);
    bool fireNextCue(); // sequential playback with hold/auto-follow in tick()
    [[nodiscard]] int currentCueIndex() const { return cueIndex_; }

    void setGrandMaster(double v) { grandMaster_ = v < 0 ? 0 : v > 1 ? 1 : v; }
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool b) { blackout_ = b; }
    [[nodiscard]] bool blackout() const { return blackout_; }
    void setFreeze(bool f) { freeze_ = f; }
    [[nodiscard]] bool frozen() const { return freeze_; }

    // Advance transports/transitions/cue holds by dt seconds (deterministic;
    // caller supplies time — no internal clock thread).
    void tick(double dt);
    [[nodiscard]] double timeSec() const { return time_; }
    // Render current output frame. `missing` lists layer ids whose content
    // could not be resolved (shown as magenta slate, never stale silently).
    ledvideo::Frame render(std::vector<std::string>* missing = nullptr);
    [[nodiscard]] ServerStats stats() const { return stats_; }

    // Deterministic placeholder frame for an asset at a position:
    // solid/text/generative are real; image/video/live are animated slates
    // (kind colour + progress bar + checker) — explicitly NOT decoded media.
    ledvideo::Frame assetFrame(const MediaAsset& asset, double positionSec) const;

private:
    ledvideo::Frame layerFrame(MediaLayer& l, std::vector<std::string>* missing);
    int width_, height_;
    ContentLibrary library_;
    MappingLayout layout_;
    std::vector<MediaLayer> layers_; // index 0 = bottom
    std::vector<MediaCue> cues_;
    int cueIndex_ = -1;
    double cueHoldElapsed_ = 0;
    double time_ = 0, grandMaster_ = 1.0;
    bool blackout_ = false, freeze_ = false;
    std::optional<ledvideo::Frame> frozenFrame_;
    ServerStats stats_{};
};

} // namespace lumen::media2
